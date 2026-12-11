/* launcher_gui_test_w789.c - W789 CTRL-LIGHT-OVERLAY: GUI-Selbsttest (Fall 75k) fuer den Schalter "Controller light
 * overlay" (cfg ctrl_light_overlay, Seite Interface > Karte Overlays, beide Spiele). Laeuft im offenen Test-Fenster
 * (ausserhalb des Bildschirms, ohne Fokus), nur eigene Dateien im TEMP (keine Spieldaten, keine Eingaben). Prueft:
 *  1 Lage (SB und LoC): Schalter nur auf Interface, in der Karte Overlays unter der Auswahl Notifications (keine
 *    Ueberlappung), Vorschau-Karte samt Hinweiszeile endet vor der Karte Launcher;
 *  2 Standard aus (wie hcfg ctrl_light_overlay 0), Klick schaltet um;
 *  3 Datei je Spiel: Oberflaeche -> user(_loc).cfg [overlay] genau eine Zeile ctrl_light_overlay -> Oberflaeche;
 *  4 ESC <-> Launcher: Wert, den ESC > General unter [overlay] ablegt, zeigt der Launcher;
 *  5 Werte wie hcfg HK_B: 7 -> an, 0 -> aus. */
#include "launcher_gui_int.h"

static int w789_overlap(const uictl_t *a, const uictl_t *b)
{
    return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h_ && b->y < a->y + a->h_;
}

static int w789_lines(const char *path, int *last, int *in_overlay)
{
    FILE *fp = NULL;
    char line[1024], sec[64] = "";
    int n = 0;
    if (u8_fopen_s(&fp, path, "r") != 0 || !fp) { return -1; }
    while (fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '[') { strncpy_s(sec, sizeof sec, line, _TRUNCATE); continue; }
        if (strncmp(line, "ctrl_light_overlay=", 19) == 0) {
            n++;
            if (last) { *last = atoi(line + 19); }
            if (in_overlay) { *in_overlay = strcmp(sec, "[overlay]") == 0; }
        }
    }
    fclose(fp);
    return n;
}

static void w789_layout(int g, char *why, size_t cap)
{
    const uictl_t *u = ui_find(ID_CTRLLIGHT), *nf = ui_find(ID_NOTIFY), *sk = ui_find(ID_OVLSKIN);
    const char *gn = g == LGAME_LOC ? "LoC" : "SB";
    loctab_set_game(g);
    show_page(P_IFACE);
    pump();
    if (!u || !nf || !sk || !ui_visible_on(u, P_IFACE) || !IsWindowVisible(u->h)) {
        _snprintf_s(why, cap, _TRUNCATE, "W789 1 %s: Schalter nicht sichtbar", gn);
        return;
    }
    if (ui_visible_on(u, P_GFX) || ui_visible_on(u, P_CTRL) || ui_visible_on(u, P_DISPLAY)) {
        _snprintf_s(why, cap, _TRUNCATE, "W789 1 %s: Schalter ausserhalb von Interface sichtbar", gn);
        return;
    }
    if (u->page != P_IFACE || u->y < nf->y + nf->h_ || u->y + u->h_ > CY0 + IF_CARD_H || u->x < CX0 ||
        u->x + u->w > COL2 || w789_overlap(u, nf) || w789_overlap(u, sk)) {
        _snprintf_s(why, cap, _TRUNCATE, "W789 1 %s: Lage %d,%d %dx%d nicht unter Notifications in der Karte Overlays (Karte bis %d)",
                    gn, u->x, u->y, u->w, u->h_, CY0 + IF_CARD_H);
        return;
    }
    if (CY0 + IF_CARD_H + 12 + 44 + IF_PV_H + 8 + 18 > IF_LCARD_Y - 12 + 4) {
        _snprintf_s(why, cap, _TRUNCATE, "W789 1: Vorschau-Karte reicht in die Karte Launcher");
    }
}

static void w789_file(char *why, size_t cap)
{
    launcher_settings_t a, b;
    char f[1300], tmp[1024];
    int g, n, last = -9, inov = 0;
    lcfg_defaults(&a);
    if (a.ctrl_light_overlay != 0) { strcpy_s(why, cap, "W789 2: Standard nicht aus"); return; }
    ui_from_settings(&a);
    if (ui_checked(ID_CTRLLIGHT)) { strcpy_s(why, cap, "W789 2: Standard-Schalter an"); return; }
    on_command(ID_CTRLLIGHT, BN_CLICKED);
    if (!ui_checked(ID_CTRLLIGHT)) { strcpy_s(why, cap, "W789 2: Klick schaltet nicht ein"); return; }
    on_command(ID_CTRLLIGHT, BN_CLICKED);
    if (ui_checked(ID_CTRLLIGHT)) { strcpy_s(why, cap, "W789 2: zweiter Klick schaltet nicht aus"); return; }
    u8_GetTempPath(tmp, sizeof tmp);
    for (g = 0; g < 2 && !why[0]; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        _snprintf_s(f, sizeof f, _TRUNCATE, "%sw789_user%s_%lu.cfg", tmp, g ? "_loc" : "", GetCurrentProcessId());
        u8_DeleteFile(f);
        ui_set_checked(ID_CTRLLIGHT, 1);
        lcfg_defaults(&b);
        ui_to_settings(&b);
        if (b.ctrl_light_overlay != 1) { _snprintf_s(why, cap, _TRUNCATE, "W789 3 %s: Schalter -> %d", g ? "LoC" : "SB", b.ctrl_light_overlay); break; }
        if (lcfg_save_user(f, &b) != 0) { strcpy_s(why, cap, "W789 3: lcfg_save_user"); break; }
        n = w789_lines(f, &last, &inov);
        if (n != 1 || last != 1 || !inov) {
            _snprintf_s(why, cap, _TRUNCATE, "W789 3 %s: %d Zeilen ctrl_light_overlay (letzte %d, [overlay] %d)", g ? "LoC" : "SB", n, last, inov);
            break;
        }
        lcfg_defaults(&a);
        if (lcfg_load_file(f, &a) != 0 || a.ctrl_light_overlay != 1) { strcpy_s(why, cap, "W789 3: Rundweg Datei"); break; }
        ui_set_checked(ID_CTRLLIGHT, 0);
        ui_from_settings(&a);
        if (!ui_checked(ID_CTRLLIGHT)) { strcpy_s(why, cap, "W789 3: Rundweg Oberflaeche"); break; }
        /* 4: Wert aus dem ESC-Menue (schlank gespeichert unter [overlay]) */
        write_file(f, "[render]\nfps_limit=120\n[overlay]\nctrl_light_overlay=0\n");
        lcfg_defaults(&a);
        a.ctrl_light_overlay = 1;
        if (lcfg_load_file(f, &a) != 0 || a.ctrl_light_overlay != 0) { strcpy_s(why, cap, "W789 4: ESC-Wert 0 nicht gelesen"); break; }
        ui_from_settings(&a);
        if (ui_checked(ID_CTRLLIGHT)) { strcpy_s(why, cap, "W789 4: ESC-Wert 0 nicht angezeigt"); break; }
        /* 5: Werte wie hcfg HK_B */
        write_file(f, "[overlay]\nctrl_light_overlay=7\n");
        lcfg_defaults(&a);
        if (lcfg_load_file(f, &a) != 0 || a.ctrl_light_overlay != 1) { strcpy_s(why, cap, "W789 5: 7 -> an"); break; }
        u8_DeleteFile(f);
    }
    u8_DeleteFile(f);
}

__declspec(noinline) void w789_gui_selftest(int *pass, int *fail)
{
    char why[300] = "";
    int keep_game = g_game, keep_page = g_page, g;
    static launcher_settings_t keep_s[2];
    for (g = 0; g < 2; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        snap_settings(&keep_s[g]);
    }
    w789_layout(LGAME_SB, why, sizeof why);
    if (!why[0]) { w789_layout(LGAME_LOC, why, sizeof why); }
    if (!why[0]) { w789_file(why, sizeof why); }
    for (g = 0; g < 2; g++) { /* Stand beider Spiele wiederherstellen */
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        ui_from_settings(&keep_s[g]);
    }
    loctab_set_game(keep_game);
    show_page(keep_page);
    pump();
    if (!why[0]) {
        GT_OK("75k W789 CTRL-LIGHT-OVERLAY (Controller light overlay: SB/LoC nur Interface, Karte Overlays unter Notifications, "
              "Standard aus, Klick schaltet, Datei je Spiel eine Zeile unter [overlay], ESC-Wert -> Launcher, 7 -> an)");
    } else {
        GT_FAIL("75k W789 CTRL-LIGHT-OVERLAY", "%s", why);
    }
}
