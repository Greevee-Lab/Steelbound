/* w860_netmenu_tests.h - W860 ISSUE-260: CONNECTION TYPE nur mit passendem Netzweg (loc_netmenu.h), Seite des
 * Menue-Widgets mit 2 Zeilen, System-Link-Block online aus. Mit SB_LOC_XBE gegen den Spielcode (Patchstelle, Tabelle,
 * Texte, Auswertung per Id). Eingebunden in loc_net_selftest.c (CHECK/CHECKF, w824_xbe_read). */
#include "loc_netmenu.h"

static int w860_wstr_eq(const uint8_t *x, size_t n, uint32_t va, const wchar_t *want)
{
    size_t i, l = wcslen(want);
    uint16_t c;
    for (i = 0; i <= l; i++) {
        if (!w824_xbe_read(x, n, va + (uint32_t)(2 * i), &c, 2)) return 0;
        if (c != (uint16_t)(i < l ? want[i] : 0)) return 0;
    }
    return 1;
}

/* Text-Id -> erster Zeiger der Sprachtabelle 0x279090 (FUN_00114F00: [0x279090 + (2*id + Sprache)*4]) */
static int w860_text_is(const uint8_t *x, size_t n, int id, const wchar_t *want)
{
    uint32_t p = 0;
    return w824_xbe_read(x, n, 0x279090u + (uint32_t)id * 8u, &p, 4) && p && w860_wstr_eq(x, n, p, want);
}

static void w860_netmenu_tests(void)
{
    int n0 = s_n, k0 = s_ok, m, i;
    uint16_t t[2 * LNM_ROWS];
    uint8_t d[7];
    char path[512];
    size_t pl = 0;
    /* Regel */
    CHECK(lnm_mode(1, 1, 1, 0, 0) == LNM_ONLINE && lnm_mode(1, 1, 0, 1, 0) == LNM_LAN && lnm_mode(1, 1, 0, 0, 0) == LNM_ALL,
          "W860: online mit Xbox Live -> ohne System Link, LAN -> ohne Xbox Live, sonst (offline/ohne Gamertag) Original");
    CHECK(lnm_mode(1, 1, 0, 1, 1) == LNM_ALL && lnm_mode(1, 1, 1, 1, 1) == LNM_ALL,
          "W860: Solo (LAN + loc_solo_start) unveraendert");
    CHECK(lnm_mode(0, 1, 1, 0, 0) == LNM_ALL && lnm_mode(0, 1, 0, 1, 0) == LNM_ALL && lnm_mode(1, 0, 1, 0, 0) == LNM_ALL,
          "W860: loc_menu_net_filter=0 bzw. ohne loc_boot -> Original (Schalter)");
    CHECK(lnm_mode(1, 1, 1, 1, 0) == LNM_LAN, "W860: LAN gewinnt gegen loc_live");
    CHECK(lnm_rows(LNM_ALL) == 3 && lnm_rows(LNM_ONLINE) == 2 && lnm_rows(LNM_LAN) == 2 && lnm_hidden_tid(LNM_ALL) == -1,
          "W860: Zeilenzahl 3 / 2 / 2");
    /* Tabellen: Reihenfolge bleibt, Hilfe-Id wandert mit */
    m = lnm_build(LNM_ONLINE, k_lnm_tab_orig, t);
    CHECK(m == 2 && t[0] == 0x160 && t[1] == 0x165 && t[2] == 0x162 && t[3] == 0x169 && t[4] == 0 && t[5] == 0,
          "W860: online -> { Xbox Live, LOAD REPLAY } mit Hilfetexten");
    m = lnm_build(LNM_LAN, k_lnm_tab_orig, t);
    CHECK(m == 2 && t[0] == 0x161 && t[1] == 0x166 && t[2] == 0x162 && t[3] == 0x169,
          "W860: LAN -> { System Link Play, LOAD REPLAY } mit Hilfetexten");
    m = lnm_build(LNM_ALL, k_lnm_tab_orig, t);
    CHECK(m == 3 && memcmp(t, k_lnm_tab_orig, sizeof t) == 0, "W860: Original -> Tabelle bitgleich");
    lnm_patch_bytes(2, 0x00ABCDEFu, d);
    CHECK(d[0] == 0x6A && d[1] == 2 && d[2] == 0x68 && d[3] == 0xEF && d[4] == 0xCD && d[5] == 0xAB && d[6] == 0x00,
          "W860: Patch 'push 2; push Tabelle' gleich lang wie das Original (7 Byte)");
    lnm_patch_bytes(3, LNM_TAB_VA, d);
    CHECK(memcmp(d, k_lnm_orig, 7) == 0, "W860: Patchbytes mit 3 Zeilen und Originaltabelle = Originalbytes");
    /* Widget: CONNECTION TYPE mit 2 Zeilen erkannt, mit 3 nicht (und umgekehrt), andere Seiten unveraendert */
    CHECK(lw_menu_screen_from_n(5, LW_TID_CONNECT, 2, LW_MODE_NONE, 0, 2) == LW_SCR_CONNECT &&
              lw_menu_screen_from_n(5, LW_TID_CONNECT, 3, LW_MODE_NONE, 0, 2) == 0 &&
              lw_menu_screen_from_n(5, LW_TID_CONNECT, 2, LW_MODE_NONE, 0, 3) == 0 &&
              lw_menu_screen_from_n(5, LW_TID_CONNECT, 2, LW_MODE_NONE, 1, 2) == 0 &&
              lw_menu_screen_from(5, LW_TID_CONNECT, 3, LW_MODE_NONE, 0) == LW_SCR_CONNECT,
          "W860: Widget erkennt CONNECTION TYPE mit der Zeilenzahl des Filters (im Live-Fluss nie)");
    CHECK(lw_menu_screen_from_n(5, LW_TID_LIVE_MENU, 2, LW_MODE_CAMP, 1, 2) == LW_SCR_LIVE &&
              lw_menu_screen_from_n(8, LW_TID_MAIN, 7, LW_MODE_MP, 1, 2) == LW_SCR_MP,
          "W860: Xbox-Live-Hauptmenue (0x160/2) und Mission Play unveraendert");
    CHECK(lw_screen_content_f(LW_SCR_CONNECT, 1) == (LW_C_QM | LW_C_CR | LW_C_MAP | LW_C_BIG) &&
              lw_screen_content_f(LW_SCR_CONNECT, 0) == lw_screen_content(LW_SCR_CONNECT) &&
              lw_screen_content_f(1, 1) == 0u && lw_screen_content_f(LW_SCR_CAMP, 1) == lw_screen_content(LW_SCR_CAMP),
          "W860: online ohne System-Link-Block, sonst Inhalte unveraendert");
    for (i = 0; i < 3; i++) /* Zeilen der Zusammenfassung (mw_sum_h/mw_render_sum zaehlen Bits LW_C_SL << k) */
        if ((LW_C_SL << i) != (i == 0 ? LW_C_SL : i == 1 ? LW_C_QM : LW_C_CR)) break;
    CHECK(i == 3, "W860: Block-Bits sl/qm/cr = 1 << Block (Zusammenfassung)");
    if (getenv_s(&pl, path, sizeof path, "SB_LOC_XBE") || pl == 0) {
        printf("  W860 gegen loc.xbe: uebersprungen (SB_LOC_XBE nicht gesetzt)\n");
    } else {
        /* 0xEDACA push 3; push 0x278B4C; push 0; call FUN_000E2870 (rel32 -> 0xE2870) */
        static const uint8_t k_call[5] = { 0x6A, 0x00, 0xE8, 0x98, 0x4D };
        /* 0xEDBEB movsx eax,word [ecx+0x14]; sub eax,0x160 (Zustand 3: Auswahl per Text-Id) */
        static const uint8_t k_sel[9] = { 0x0F, 0xBF, 0x41, 0x14, 0x2D, 0x60, 0x01, 0x00, 0x00 };
        /* 0xEDB1A push 1; push 1; push 0x161; call FUN_000E1350 (Netzkabel: System Link sperren, per Id) */
        static const uint8_t k_lock[9] = { 0x6A, 0x01, 0x6A, 0x01, 0x68, 0x61, 0x01, 0x00, 0x00 };
        FILE *f = NULL;
        uint8_t *x = NULL, b[12];
        uint16_t tab[2 * LNM_ROWS];
        size_t n = 0;
        if (fopen_s(&f, path, "rb") == 0 && f) {
            fseek(f, 0, SEEK_END);
            n = (size_t)ftell(f);
            fseek(f, 0, SEEK_SET);
            x = (uint8_t *)malloc(n ? n : 1);
            if (x && fread(x, 1, n, f) != n) n = 0;
            fclose(f);
        }
        CHECK(x && n >= 0x1000, "W860: loc.xbe lesbar");
        if (x && n >= 0x1000) {
            CHECK(w824_xbe_read(x, n, LNM_PATCH_VA, b, 7) && memcmp(b, k_lnm_orig, 7) == 0,
                  "W860 loc.xbe: 0xEDACA 'push 3; push 0x278B4C' wie im Patch erwartet");
            CHECK(w824_xbe_read(x, n, LNM_PATCH_VA + 7u, b, 5) && memcmp(b, k_call, 5) == 0,
                  "W860 loc.xbe: danach push 0; call FUN_000E2870 (Menue aus Tabelle)");
            CHECK(w824_xbe_read(x, n, LNM_TAB_VA, tab, sizeof tab) && memcmp(tab, k_lnm_tab_orig, sizeof tab) == 0,
                  "W860 loc.xbe: Tabelle 0x278B4C = Xbox Live, System Link Play, LOAD REPLAY (mit Hilfe-Ids)");
            CHECK(w860_text_is(x, n, 0x15F, L"CONNECTION TYPE") && w860_text_is(x, n, 0x160, L"Xbox Live") &&
                      w860_text_is(x, n, 0x161, L"System Link Play") && w860_text_is(x, n, 0x162, L"LOAD REPLAY"),
                  "W860 loc.xbe: Texte 0x15F..0x162");
            CHECK(w824_xbe_read(x, n, 0xEDBEBu, b, 9) && memcmp(b, k_sel, 9) == 0,
                  "W860 loc.xbe: Auswahl per Text-Id (0xEDBEB), kein Index");
            CHECK(w824_xbe_read(x, n, 0xEDB1Au, b, 9) && memcmp(b, k_lock, 9) == 0,
                  "W860 loc.xbe: Kabelsperre trifft System Link per Id (fehlt die Zeile: nichts)");
        }
        free(x);
    }
    printf("W860 netmenu: %d/%d OK\n", s_ok - k0, s_n - n0);
}
