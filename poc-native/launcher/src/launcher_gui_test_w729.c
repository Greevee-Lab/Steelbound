/* launcher_gui_test_w729.c - W729 RB-OFF: GUI-Selbsttest (Fall 77i). Laeuft im offenen Test-Fenster (ausserhalb des
 * Bildschirms, ohne Fokus), nur Fixtures im TEMP-Ordner (g_ucfg_test, nie die echte user.cfg).
 * Nutzer 5.12.: Rollback voruebergehend aus Launcher und Anzeige entfernt, Code bleibt im Spiel.
 *  1 Alter Wert Rollback fest (launcher_loc_rollback=1, launcher_loc_net_auto=0, Rollback-Teile auf Nicht-Standard): Auswahl
 *    Netzmodus steht grau auf Lockstep, Rollback-Teile grau mit Hinweis, Lockstep-Teile bedienbar, kein Hinweis
 *    "Netzwerk-Testeinstellungen" (lnet_is_default), Start-Kette mit Eingabeschicht ohne Rollback-Werte
 *    (loc_rb_input=1, kein loc_net_auto=0, kein loc_rb_opts lowd=0).
 *  2 Bedienversuche (Auswahl Auto/Rollback, Klick-Weg des Selbsttests, grauer Rollback-Schalter) aendern weder Werte noch
 *    Datei (byte-gleich, gespeicherte Werte bleiben fuer die Rueckkehr von Rollback).
 *  3 Alter Wert Lockstep (launcher_loc_rollback=0): ebenfalls grau Lockstep, Start mit Eingabeschicht (loc_rb_input=1,
 *    Bots bleiben moeglich; Lockstep entscheidet der Client).
 *  4 Hinweise EN/DE vorhanden, verschieden, passen in Layout a/b (Regelfeld der Karte Netzmodus einzeilig, Kartentext und
 *    Zeilenhinweis der Rollback-Karte einzeilig). */
#include "launcher_gui_int.h"

int lnet_id_grey(int id); /* launcher_gui_loc.c (W473) */

static void w729_raw(const char *path, char *buf, size_t cap)
{
    FILE *f = NULL;
    size_t n = 0;
    if (u8_fopen_s(&f, path, "rb") == 0 && f) {
        n = fread(buf, 1, cap - 1, f);
        fclose(f);
    }
    buf[n] = '\0';
}

static void w729_write(const char *path, const char *txt)
{
    FILE *f = NULL;
    if (u8_fopen_s(&f, path, "w") == 0 && f) {
        fputs(txt, f);
        fclose(f);
    }
}

/* Zustand der Seite Network bei Rollback aus pruefen (1 + 3) */
static void w729_page(char *why, size_t cap, const char *tag)
{
    static const int kRb[] = { ID_LNET_OWN, ID_LOC_SMOOTH, ID_LNET_LOWD };
    static const int kLs[] = { ID_LNET_LSCU, ID_LNET_LSCALM, ID_LNET_LSHOLD, ID_LNET_LSIL };
    HWND c = ctl(ID_LNET_RB);
    int i;
    if (!c || ComboBox_GetCurSel(c) != 2 || ComboBox_GetCount(c) != 3 || IsWindowEnabled(c) || !IsWindowVisible(c)) {
        _snprintf_s(why, cap, _TRUNCATE, "W729 %s: Netzmodus Auswahl %d von %d, bedienbar %d", tag, c ? ComboBox_GetCurSel(c) : -9,
                    c ? ComboBox_GetCount(c) : -9, c ? IsWindowEnabled(c) : -9);
        return;
    }
    for (i = 0; i < 3; i++) {
        if (IsWindowEnabled(ctl(kRb[i])) || !lnet_id_grey(kRb[i])) {
            _snprintf_s(why, cap, _TRUNCATE, "W729 %s: Rollback-Teil %d nicht grau", tag, kRb[i]);
            return;
        }
    }
    for (i = 0; i < 4; i++) {
        if (!IsWindowEnabled(ctl(kLs[i])) || lnet_id_grey(kLs[i])) {
            _snprintf_s(why, cap, _TRUNCATE, "W729 %s: Lockstep-Teil %d grau", tag, kLs[i]);
            return;
        }
    }
    if (!lnet_is_default()) {
        _snprintf_s(why, cap, _TRUNCATE, "W729 %s: Hinweis Netzwerk-Testeinstellungen trotz gesperrter Rollback-Teile", tag);
    }
}

/* 4: Hinweise passen (Lagen wie paint_lnet/lnet_geo) */
static void w729_texts(char *why, size_t cap, const char *tag)
{
    RECT r0, r2;
    int cw = COLW - 36;
    lnet_rule_rect(0, &r0);
    lnet_rule_rect(2, &r2);
    if (!ui_text_fits(F_TINY, LT("gui.lnet_rb_off"), r0.left + 6, r0.top, r2.right - r0.left - 12, r0.bottom - r0.top, 1))
        _snprintf_s(why, cap, _TRUNCATE, "W729 4 %s: Hinweis Netzmodus passt nicht: %s", tag, LT("gui.lnet_rb_off"));
    else if (!ui_text_fits(F_TINY, LT("gui.lnet_rb_off_desc"), COL2 + 18, 0, cw, 18, 1))
        _snprintf_s(why, cap, _TRUNCATE, "W729 4 %s: Text Rollback-Karte passt nicht: %s", tag, LT("gui.lnet_rb_off_desc"));
    else if (!ui_text_fits(F_TINY, LT("gui.lnet_rb_off_short"), COL2 + 18 + 46, 0, cw - 46, 22, 1))
        _snprintf_s(why, cap, _TRUNCATE, "W729 4 %s: Zeilenhinweis passt nicht: %s", tag, LT("gui.lnet_rb_off_short"));
    else if (!ui_text_fits(F_TINY, LT("gui.lnet_ls_when_all"), CX0 + 18, 0, cw, 18, 1))
        _snprintf_s(why, cap, _TRUNCATE, "W729 4 %s: Text Lockstep-Karte passt nicht", tag);
}

__declspec(noinline) void w729_gui_selftest(int *pass, int *fail)
{
    static const char kOldRb[] =
        "[display]\nwidth=1280\n# fremde Zeile W729\nlauncher_loc_rollback=1\nlauncher_loc_net_auto=0\n"
        "launcher_loc_own_predict=0\nlauncher_loc_low_delay=0\nlauncher_loc_smooth_opp=2\n";
    static const int kLay[2][2] = { { LLAY_A, LLAY_SZ_NORMAL }, { LLAY_B, LLAY_SZ_NORMAL } };
    static char a0[4096], a[4096];
    char why[400] = "", tmp[1024], cfg[1300], keep_lang[8], s[600], en[300], tag[32];
    int keep_game = g_game, keep_page = g_page, off0 = g_lnet_rb_off, shot0 = g_o.shot, id0 = g_lay.id, sz0 = g_lay.size;
    int rb0 = g_loc_rb_on, au0 = g_loc_net_auto, own0 = g_loc_own_pred, lowd0 = g_loc_lowd, sm0 = g_loc_smooth_opp, k, li;
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(cfg, sizeof cfg, _TRUNCATE, "%sw729_user_%lu.cfg", tmp, GetCurrentProcessId());
    g_lnet_rb_off = 1; /* Auslieferungszustand */
    sb_lang_set("en");
    ui_apply_language();
    loctab_set_game(LGAME_LOC);
    show_page(P_LNET);
    mp_nav_sub(MPS_NET);
    /* 1: alter Wert Rollback fest */
    w729_write(cfg, kOldRb);
    strcpy_s(g_ucfg_test, sizeof g_ucfg_test, cfg);
    onl_load();
    onl_sync_ui();
    pump();
    w729_raw(cfg, a0, sizeof a0);
    if (g_page != P_LNET || mp_sub_cur() != MPS_NET)
        _snprintf_s(why, sizeof why, _TRUNCATE, "W729 1: Unterseite Network nicht offen (%d/%d)", g_page, mp_sub_cur());
    else if (!g_loc_rb_on || g_loc_net_auto || g_loc_own_pred || g_loc_lowd || g_loc_smooth_opp != 2)
        _snprintf_s(why, sizeof why, _TRUNCATE, "W729 1: gespeicherte Werte nicht gelesen (rb %d auto %d own %d lowd %d sm %d)",
                    g_loc_rb_on, g_loc_net_auto, g_loc_own_pred, g_loc_lowd, g_loc_smooth_opp);
    if (!why[0]) w729_page(why, sizeof why, "1 alt Rollback");
    if (!why[0]) {
        s[0] = '\0';
        loc_net_set_append(s, sizeof s);
        if (strcmp(s, "loc_rb_input=1;loc_own_predict=0;loc_smooth_opp=2") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "W729 1: Start-Kette '%s'", s);
    }
    /* 2: Bedienversuche aendern nichts */
    if (!why[0]) {
        int m;
        for (m = 0; m < 2 && !why[0]; m++) {
            ComboBox_SetCurSel(ctl(ID_LNET_RB), m);
            on_command(ID_LNET_RB, CBN_SELCHANGE);
            pump();
            if (ComboBox_GetCurSel(ctl(ID_LNET_RB)) != 2 || !g_loc_rb_on || g_loc_net_auto)
                _snprintf_s(why, sizeof why, _TRUNCATE, "W729 2: Auswahl %d wirkte (Anzeige %d, rb %d auto %d)", m,
                            ComboBox_GetCurSel(ctl(ID_LNET_RB)), g_loc_rb_on, g_loc_net_auto);
        }
        on_command(ID_LNET_RB, BN_CLICKED); /* Klick-Weg der alten Selbsttests (W392) */
        on_command(ID_LNET_OWN, BN_CLICKED);
        on_command(ID_LNET_LOWD, BN_CLICKED);
        pump();
        w729_raw(cfg, a, sizeof a);
        if (!why[0] && (!g_loc_rb_on || g_loc_own_pred || g_loc_lowd || strcmp(a, a0) != 0))
            _snprintf_s(why, sizeof why, _TRUNCATE, "W729 2: Klick aenderte Werte/Datei (rb %d own %d lowd %d): %.160s",
                        g_loc_rb_on, g_loc_own_pred, g_loc_lowd, a);
        if (!why[0]) w729_page(why, sizeof why, "2 nach Bedienversuch");
    }
    /* 3: alter Wert Lockstep */
    if (!why[0]) {
        w729_write(cfg, "# fremde Zeile W729\nlauncher_loc_rollback=0\n");
        onl_load();
        onl_sync_ui();
        pump();
        w729_page(why, sizeof why, "3 alt Lockstep");
        if (!why[0]) {
            s[0] = '\0';
            loc_net_set_append(s, sizeof s);
            if (g_loc_rb_on || strcmp(s, "loc_rb_input=1;loc_own_predict=1;loc_smooth_opp=1") != 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "W729 3: Start-Kette '%s' (rb %d)", s, g_loc_rb_on);
        }
    }
    /* 4: Hinweise EN/DE, Layout a/b */
    if (!why[0]) {
        strcpy_s(en, sizeof en, LT("gui.lnet_rb_off"));
        if (!strstr(en, "temporarily disabled") || !strstr(en, "lockstep"))
            _snprintf_s(why, sizeof why, _TRUNCATE, "W729 4: Hinweis EN '%s'", en);
    }
    g_o.shot = 2; /* Shots-Modus: Layoutwechsel speichert nichts */
    for (k = 0; k < 2 && !why[0]; k++) {
        lay_switch(kLay[k][0], kLay[k][1]);
        pump();
        for (li = 0; li < 2 && !why[0]; li++) {
            sb_lang_set(li ? "de" : "en");
            ui_apply_language();
            _snprintf_s(tag, sizeof tag, _TRUNCATE, "%s %d", li ? "de" : "en", kLay[k][0]);
            if (li && strcmp(LT("gui.lnet_rb_off"), en) == 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "W729 4: Hinweis DE fehlt (gleich EN)");
            if (!why[0]) w729_texts(why, sizeof why, tag);
            if (!why[0]) w729_page(why, sizeof why, tag);
        }
    }
    lay_switch(id0, sz0);
    g_o.shot = shot0;
    /* aufraeumen */
    u8_DeleteFile(cfg);
    g_ucfg_test[0] = '\0';
    g_lnet_rb_off = off0;
    g_loc_rb_on = rb0;
    g_loc_net_auto = au0;
    g_loc_own_pred = own0;
    g_loc_lowd = lowd0;
    g_loc_smooth_opp = sm0;
    onl_sync_ui();
    mp_nav_sub(MPS_MATCH);
    sb_lang_set(keep_lang);
    ui_apply_language();
    loctab_set_game(keep_game);
    show_page(keep_page);
    if (!why[0]) {
        GT_OK("77i W729 RB-OFF (rollback temporarily off: network mode greyed on Lockstep with hint EN/DE, rollback parts greyed, "
              "lockstep parts usable; old Rollback/Lockstep values read but never applied or rewritten; every LoC start with "
              "input layer, without loc_net_auto=0/lowd; hints fit in layout a/b)");
    } else {
        GT_FAIL("77i W729 RB-OFF", "%s", why);
    }
}
