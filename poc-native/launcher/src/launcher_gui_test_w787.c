/* launcher_gui_test_w787.c - W787 NOTIFY: GUI-Selbsttest (Fall 75j) fuer die Auswahl "Notifications" (cfg notify_level,
 * Seite Interface > Karte Overlays, beide Spiele). Laeuft im offenen Test-Fenster (ausserhalb des Bildschirms, ohne
 * Fokus), nur eigene Dateien im TEMP (keine Spieldaten, keine Eingaben). Prueft:
 *  1 Lage (SB und LoC): Auswahl nur auf Interface, in der Karte Overlays unter den Listen Stil/Farbschema (keine
 *    Ueberlappung), Spalte wie "Overlay style"; Vorschau-Karte samt Hinweiszeile endet vor der Karte Launcher;
 *  2 drei Eintraege (Aus / Nur Warnungen / Alle), Standard Alle (wie hcfg notify_level 2);
 *  3 Datei je Spiel: Oberflaeche -> user(_loc).cfg [overlay] genau eine Zeile notify_level -> Oberflaeche;
 *  4 ESC <-> Launcher: Wert, den ESC > General unter [overlay] ablegt, zeigt der Launcher;
 *  5 Klemmen: ungueltige Werte (7, -1) fallen auf Alle (wie hcfg HK_C 0..2, Standard 2). */
#include "launcher_gui_int.h"

static int w787_overlap(const uictl_t *a, const uictl_t *b)
{
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h_ && b->y < a->y + a->h_;
}

static int w787_lines(const char *path, int *last, int *in_overlay)
{
    FILE *fp = NULL;
    char line[1024], sec[64] = "";
    int n = 0;
    if (u8_fopen_s(&fp, path, "r") != 0 || !fp) { return -1; }
    while (fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '[') { strncpy_s(sec, sizeof sec, line, _TRUNCATE); continue; }
        if (strncmp(line, "notify_level=", 13) == 0) {
            n++;
            if (last) { *last = atoi(line + 13); }
            if (in_overlay) { *in_overlay = strcmp(sec, "[overlay]") == 0; }
        }
    }
    fclose(fp);
    return n;
}

static void w787_layout(int g, char *why, size_t cap)
{
    const uictl_t *u = ui_find(ID_NOTIFY), *sk = ui_find(ID_OVLSKIN), *sc = ui_find(ID_OVLSCHEME);
    const char *gn = g == LGAME_LOC ? "LoC" : "SB";
    loctab_set_game(g);
    show_page(P_IFACE);
    pump();
    if (!u || !sk || !sc || !ui_visible_on(u, P_IFACE) || !IsWindowVisible(u->h)) {
        _snprintf_s(why, cap, _TRUNCATE, "W787 1 %s: Auswahl nicht sichtbar", gn);
        return;
    }
    if (ui_visible_on(u, P_GFX) || ui_visible_on(u, P_AUDIO) || ui_visible_on(u, P_DISPLAY)) {
        _snprintf_s(why, cap, _TRUNCATE, "W787 1 %s: Auswahl ausserhalb von Interface sichtbar", gn);
        return;
    }
    if (u->page != P_IFACE || u->x != sk->x || u->y <= sk->y + sk->h_ || u->y + u->h_ > CY0 + IF_CARD_H ||
        u->x + u->w > CX0 + CW || w787_overlap(u, sk) || w787_overlap(u, sc)) {
        _snprintf_s(why, cap, _TRUNCATE, "W787 1 %s: Lage %d,%d %dx%d nicht unter den Listen in der Karte Overlays (Karte bis %d)",
                    gn, u->x, u->y, u->w, u->h_, CY0 + IF_CARD_H);
        return;
    }
    if (CY0 + IF_CARD_H + 12 + 44 + IF_PV_H + 8 + 18 > IF_LCARD_Y - 12 + 4) {
        _snprintf_s(why, cap, _TRUNCATE, "W787 1: Vorschau-Karte reicht in die Karte Launcher");
        return;
    }
    if (ComboBox_GetCount(u->h) != 3) {
        _snprintf_s(why, cap, _TRUNCATE, "W787 2 %s: %d Eintraege statt 3", gn, (int)ComboBox_GetCount(u->h));
    }
}

static void w787_file(char *why, size_t cap)
{
    launcher_settings_t a, b;
    char f[1300], tmp[1024];
    int g, n, last = -9, inov = 0;
    lcfg_defaults(&a);
    if (a.notify_level != 2) { strcpy_s(why, cap, "W787 2: Standard nicht Alle"); return; }
    ui_from_settings(&a);
    if (ComboBox_GetCurSel(ctl(ID_NOTIFY)) != 2) { strcpy_s(why, cap, "W787 2: Standard-Auswahl nicht Alle"); return; }
    u8_GetTempPath(tmp, sizeof tmp);
    for (g = 0; g < 2 && !why[0]; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        _snprintf_s(f, sizeof f, _TRUNCATE, "%sw787_user%s_%lu.cfg", tmp, g ? "_loc" : "", GetCurrentProcessId());
        u8_DeleteFile(f);
        ComboBox_SetCurSel(ctl(ID_NOTIFY), 1); /* Nur Warnungen */
        lcfg_defaults(&b);
        ui_to_settings(&b);
        if (b.notify_level != 1) { _snprintf_s(why, cap, _TRUNCATE, "W787 3 %s: Auswahl -> %d", g ? "LoC" : "SB", b.notify_level); break; }
        if (lcfg_save_user(f, &b) != 0) { strcpy_s(why, cap, "W787 3: lcfg_save_user"); break; }
        n = w787_lines(f, &last, &inov);
        if (n != 1 || last != 1 || !inov) {
            _snprintf_s(why, cap, _TRUNCATE, "W787 3 %s: %d Zeilen notify_level (letzte %d, [overlay] %d)", g ? "LoC" : "SB", n, last, inov);
            break;
        }
        lcfg_defaults(&a);
        if (lcfg_load_file(f, &a) != 0 || a.notify_level != 1) { strcpy_s(why, cap, "W787 3: Rundweg Datei"); break; }
        ui_from_settings(&a);
        if (ComboBox_GetCurSel(ctl(ID_NOTIFY)) != 1) { strcpy_s(why, cap, "W787 3: Rundweg Oberflaeche"); break; }
        /* 4: Wert aus dem ESC-Menue (schlank gespeichert unter [overlay]) */
        write_file(f, "[render]\nfps_limit=120\n[overlay]\nnotify_level=0\n");
        lcfg_defaults(&a);
        if (lcfg_load_file(f, &a) != 0 || a.notify_level != 0) { strcpy_s(why, cap, "W787 4: ESC-Wert 0 nicht gelesen"); break; }
        ui_from_settings(&a);
        if (ComboBox_GetCurSel(ctl(ID_NOTIFY)) != 0) { strcpy_s(why, cap, "W787 4: ESC-Wert 0 nicht angezeigt"); break; }
        /* 5: Klemmen */
        write_file(f, "[overlay]\nnotify_level=7\n");
        lcfg_defaults(&a);
        if (lcfg_load_file(f, &a) != 0 || a.notify_level != 2) { strcpy_s(why, cap, "W787 5: Klemmen 7 -> Alle"); break; }
        write_file(f, "[overlay]\nnotify_level=-1\n");
        lcfg_defaults(&a);
        if (lcfg_load_file(f, &a) != 0 || a.notify_level != 2) { strcpy_s(why, cap, "W787 5: Klemmen -1 -> Alle"); break; }
        u8_DeleteFile(f);
    }
    u8_DeleteFile(f);
}

__declspec(noinline) void w787_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int keep_game = g_game, keep_page = g_page, g;
    static launcher_settings_t keep_s[2];
    for (g = 0; g < 2; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        snap_settings(&keep_s[g]);
    }
    w787_layout(LGAME_SB, why, sizeof why);
    if (!why[0]) { w787_layout(LGAME_LOC, why, sizeof why); }
    if (!why[0]) { w787_file(why, sizeof why); }
    for (g = 0; g < 2; g++) { /* Stand beider Spiele wiederherstellen */
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        ui_from_settings(&keep_s[g]);
    }
    loctab_set_game(keep_game);
    show_page(keep_page);
    pump();
    if (!why[0]) {
        GT_OK("75j W787 NOTIFY (Notifications: SB/LoC nur Interface, Karte Overlays unter Stil/Farbschema, 3 Stufen, Standard "
              "Alle, Datei je Spiel eine Zeile unter [overlay], ESC-Wert -> Launcher, Klemmen 7/-1 -> Alle)");
    } else {
        GT_FAIL("75j W787 NOTIFY", "%s", why);
    }
}
