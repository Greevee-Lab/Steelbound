/* launcher_gui_test_w873.c - W873 LOADOUT-DEFAULTS (#263): Selbsttest Karte "Community default loadouts" (Fall 74aa).
 * Kern (launcher_wpreset.c, synthetische Tabelle/Pilotdateien) und Oberflaeche mit eigener Test-HDD, Test-Tabelle und
 * Test-user_loc.cfg im eigenen TEMP - nie echte Spielstaende. */
#include "launcher_gui_int.h"
#include "launcher_wpreset.h"
#include "loc_wpreset_file.h"

extern int g_loc_wpreset;

#define WHY(m)                                                    \
    do {                                                          \
        if (!why[0]) _snprintf_s(why, sizeof why, _TRUNCATE, "%s", m); \
    } while (0)

static int w873_put(const wchar_t *p, const void *d, size_t n)
{
    FILE *f = NULL;
    size_t w;
    if (_wfopen_s(&f, p, L"wb") != 0 || !f) return 0;
    w = fwrite(d, 1, n, f);
    return fclose(f) == 0 && w == n;
}

static size_t w873_get(const wchar_t *p, uint8_t *d, size_t cap)
{
    FILE *f = NULL;
    size_t n;
    if (_wfopen_s(&f, p, L"rb") != 0 || !f) return 0;
    n = fread(d, 1, cap, f);
    fclose(f);
    return n;
}

static void w873_rm(const wchar_t *d)
{
    wchar_t pat[1300], p[1300];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    _snwprintf_s(pat, 1300, _TRUNCATE, L"%s\\*", d);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf_s(p, 1300, _TRUNCATE, L"%s\\%s", d, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) w873_rm(p);
            else DeleteFileW(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(d);
}

void w873_gui_selftest(int *pass, int *fail)
{
    static uint8_t pil[LWPF_SIZE], cur[LWPF_SIZE + 16];
    static const char kTab[] = "# W873 GUI-Test (erfunden)\r\n0 A 0D 0E FF 03 11 FF 00\r\n2 B 12 FF FF 07 FF FF FF\r\n";
    char why[300] = "", msg[200], tmp8[1024], cfg[1200], lcfg[1200], buf[4096], t[900];
    wchar_t tmp[1024], root[1100], p[1200], dir[1200];
    const int g0 = g_game, wp0 = g_loc_wpreset;
    const uint32_t sz = LWPF_SIZE;
    size_t i;
    FILE *f = NULL;
    u8_GetTempPath(tmp8, sizeof tmp8);
    u8_to_w(tmp8, tmp, 1024);
    i = wcslen(tmp);
    if (i && (tmp[i - 1] == L'\\' || tmp[i - 1] == L'/')) tmp[i - 1] = 0;
    /* 1 Kern */
    if (lwpl_selftest(tmp, msg, sizeof msg) == 0) {
        GT_OK("74aa W873 loadouts core: table, find, apply only TYPE A/B/C bytes (invalid set and foreign signature "
              "untouched), backup bit-identical, apply twice = nothing, undo bit-identical, undo keeps a played file, "
              "W434 fallback folder");
    } else {
        GT_FAIL("74aa W873 loadouts core", "%s", msg);
    }
    /* 2 Oberflaeche */
    _snwprintf_s(root, 1100, _TRUNCATE, L"%s\\sb_w873_gui_%lu", tmp, GetCurrentProcessId());
    w873_rm(root);
    CreateDirectoryW(root, NULL);
    _snwprintf_s(g_wpl_test_table, 600, _TRUNCATE, L"%s\\loc_loadouts_community.txt", root);
    _snwprintf_s(g_wpl_test_hdd, 600, _TRUNCATE, L"%s\\hdd_LOC", root);
    _snprintf_s(cfg, sizeof cfg, _TRUNCATE, "%sw873_gui_user_%lu.cfg", tmp8, GetCurrentProcessId());
    if (u8_fopen_s(&f, cfg, "wb") == 0 && f) {
        fputs("# w873\r\n", f);
        fclose(f);
    }
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, cfg);
    game_cfg_path(LGAME_LOC, lcfg, sizeof lcfg);
    DeleteFileA(lcfg);
    loctab_set_game(LGAME_LOC);
    wpl_load();
    /* a W897: die Karte ist im Hangar aufgegangen - auf LoC > Tools nur "Open Hangar...", die Wege bleiben als Befehle */
    if (!ui_visible_on(ui_find(ID_LOC_HANGAR), P_TOOLS) || ui_visible_on(ui_find(ID_LOC_HANGAR), P_GFX) ||
        ui_find(ID_LOC_WPRESET) || ui_find(ID_LOC_WPAPPLY) || ui_find(ID_LOC_WPUNDO))
        WHY("LoC > Tools: only the Hangar card");
    loctab_set_game(LGAME_SB);
    if (ui_visible_on(ui_find(ID_LOC_HANGAR), P_TOOLS)) WHY("hidden in SB");
    loctab_set_game(LGAME_LOC);
    /* b ohne Tabelle: nicht verfuegbar, Hinweis; Standard = LWPL_DEFAULT_ON */
    wpl_sync_ui();
    if (wpl_avail(ID_LOC_WPRESET) || wpl_avail(ID_LOC_WPAPPLY) || wpl_avail(ID_LOC_WPUNDO))
        WHY("no table: toggle/apply/undo must be unavailable");
    if (!strstr(wpl_card_text(t, sizeof t), "loc_loadouts_community.txt")) WHY("no table: hint names the file");
    if (g_loc_wpreset != LWPL_DEFAULT_ON) WHY("default = LWPL_DEFAULT_ON");
    on_command(ID_LOC_WPRESET, BN_CLICKED);
    if (g_loc_wpreset != LWPL_DEFAULT_ON) WHY("no table: click does not change the option");
    /* c mit Tabelle: frei, Umlegen -> user_loc.cfg (vorgemerkt ohne Datei, nachgetragen beim Speichern) */
    if (!w873_put(g_wpl_test_table, kTab, sizeof kTab - 1)) WHY("write test table");
    wpl_sync_ui();
    if (!wpl_avail(ID_LOC_WPRESET) || !wpl_avail(ID_LOC_WPAPPLY) || wpl_avail(ID_LOC_WPUNDO))
        WHY("table: toggle/apply available, undo not (no backup)");
    if (strstr(wpl_card_text(t, sizeof t), "loc_loadouts_community.txt")) WHY("table: no missing hint");
    on_command(ID_LOC_WPRESET, BN_CLICKED);
    if (g_loc_wpreset == LWPL_DEFAULT_ON || u8_GetFileAttributes(lcfg) != INVALID_FILE_ATTRIBUTES)
        WHY("toggle without user_loc.cfg: value kept, file not created");
    if (u8_fopen_s(&f, lcfg, "wb") == 0 && f) {
        fputs("loc_widescreen=1\r\n", f);
        fclose(f);
    }
    wpl_flush();
    gt_read(lcfg, buf, sizeof buf);
    if (!strstr(buf, "loc_wpreset=") || !strstr(buf, "loc_widescreen=1")) WHY("pending value written after the file exists");
    on_command(ID_LOC_WPRESET, BN_CLICKED);
    gt_read(lcfg, buf, sizeof buf);
    if (g_loc_wpreset != LWPL_DEFAULT_ON || !strstr(buf, LWPL_DEFAULT_ON ? "loc_wpreset=1" : "loc_wpreset=0"))
        WHY("toggle back -> user_loc.cfg");
    if (u8_fopen_s(&f, lcfg, "ab") == 0 && f) { /* Wert des Nutzers wird gelesen (letzte Zeile gewinnt) */
        fputs(LWPL_DEFAULT_ON ? "loc_wpreset=0\r\n" : "loc_wpreset=1\r\n", f);
        fclose(f);
    }
    wpl_load();
    if (g_loc_wpreset == LWPL_DEFAULT_ON) WHY("value read from user_loc.cfg");
    /* d Jetzt uebernehmen: Spiel laeuft -> nichts; Rueckfrage nein -> nichts; ja -> geschrieben, Undo frei */
    memset(pil, 0, LWPF_HDR);
    memcpy(pil, &sz, 4);
    for (i = LWPF_HDR; i < LWPF_SIZE; i++) pil[i] = (uint8_t)(i * 13u);
    _snwprintf_s(dir, 1200, _TRUNCATE, L"%s\\TDATA", g_wpl_test_hdd);
    CreateDirectoryW(g_wpl_test_hdd, NULL);
    CreateDirectoryW(dir, NULL);
    wcscat_s(dir, 1200, L"\\43430009");
    CreateDirectoryW(dir, NULL);
    wcscat_s(dir, 1200, L"\\SYSTEMLINK");
    CreateDirectoryW(dir, NULL);
    _snwprintf_s(p, 1200, _TRUNCATE, L"%s\\LINKUSER", dir);
    if (!w873_put(p, pil, LWPF_SIZE)) WHY("write test pilot");
    g_wpl_test_running = 1;
    g_wpl_confirm_auto = 1;
    on_command(ID_LOC_WPAPPLY, BN_CLICKED);
    if (w873_get(p, cur, sizeof cur) != LWPF_SIZE || memcmp(cur, pil, LWPF_SIZE) != 0) WHY("game running: nothing written");
    g_wpl_test_running = 0;
    g_wpl_confirm_auto = 0;
    on_command(ID_LOC_WPAPPLY, BN_CLICKED);
    if (w873_get(p, cur, sizeof cur) != LWPF_SIZE || memcmp(cur, pil, LWPF_SIZE) != 0) WHY("answer no: nothing written");
    g_wpl_confirm_auto = 1;
    on_command(ID_LOC_WPAPPLY, BN_CLICKED);
    if (w873_get(p, cur, sizeof cur) != LWPF_SIZE || memcmp(cur, pil, LWPF_SIZE) == 0) WHY("answer yes: pilot written");
    wpl_sync_ui();
    if (!wpl_avail(ID_LOC_WPUNDO)) WHY("undo available after apply");
    /* e Rueckgaengig: bitgleich, danach grau */
    on_command(ID_LOC_WPUNDO, BN_CLICKED);
    if (w873_get(p, cur, sizeof cur) != LWPF_SIZE || memcmp(cur, pil, LWPF_SIZE) != 0) WHY("undo: bit-identical");
    if (wpl_avail(ID_LOC_WPUNDO)) WHY("undo unavailable after undo");
    /* Aufraeumen */
    g_wpl_test_running = g_wpl_confirm_auto = -1;
    g_wpl_test_table[0] = g_wpl_test_hdd[0] = 0;
    g_ucfg_test[0] = '\0';
    DeleteFileA(lcfg);
    DeleteFileA(cfg);
    w873_rm(root);
    g_loc_wpreset = wp0;
    loctab_set_game(g0);
    wpl_sync_ui();
    if (!why[0]) {
        GT_OK("74aa W873 'Community default loadouts' (W897: LoC > Tools shows the Hangar card, commands stay), "
              "unavailable with hint without table, default "
              "LWPL_DEFAULT_ON, toggle -> loc_wpreset in user_loc.cfg (pending without file), Apply now blocked while "
              "the game runs / on 'no', writes on 'yes', Undo bit-identical and then grey");
    } else {
        GT_FAIL("74aa W873 card", "%s", why);
    }
}
