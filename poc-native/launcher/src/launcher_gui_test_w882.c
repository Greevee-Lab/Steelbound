/* launcher_gui_test_w882.c - W882 REPLAY-KAMERA: GUI-Selbsttest (Fall 74ab). Laeuft im offenen Test-Fenster
 * (ausserhalb des Bildschirms, ohne Fokus), ohne Client und ohne Dateien. Prueft (Nachtrag 13.12.: Steuerung statt Tools):
 *  1 Karte nicht mehr auf Tools: SB ohne Punkt Tools (Sprung landet auf Advanced), Elemente der Karte auf Tools nie
 *    sichtbar (beide Spiele)
 *  2 Steuerung hat zwei Unterpunkte (Controller / Replay camera), beide Spiele: Replay camera zeigt nur Schalter,
 *    Listen, Kolben und "Tasten belegen...", Controller nur die bisherigen Elemente; Elternpunkt = Controller
 *  3 Belegungsliste: eigene Gruppe Replay camera (replay_freecam + 21 rcam_*), W457-Aktionen bleiben Client-Aktionen
 *  4 Kartentext/Tastenliste zeigen die Belegung aus dem Profil: Standard F7, umbelegt F9 (kein festes F7)
 *  5 Werte: Schalter + Listen <-> Einstellungen (replay_freecam, Tempo, Daempfung, Sichtfeld, Tiefenschaerfe, Fokus,
 *    Staerke), Standard aus
 *  6 Texte EN/DE vorhanden, kein festes "F7" */
#include "launcher_gui_int.h"

static int w882_shown(int id)
{
    HWND h = ctl(id);
    return h && IsWindowVisible(h);
}

__declspec(noinline) void w882_gui_selftest(int *pass, int *fail)
{
    static const int kRc[] = { ID_RCAM_ON, ID_RCAM_SPEED, ID_RCAM_DAMP, ID_RCAM_FOV, ID_RCAM_DOF, ID_RCAM_FOCUS,
                               ID_RCAM_STR, ID_RCAM_XEXP, ID_RCAM_BIND };
    static const int kCt[] = { ID_CTRL_BIND, ID_CTRL_PROF, ID_KEYS, ID_CTRL_SBC, ID_MOUSE_MODE };
    char why[400] = "", t[800];
    int keep_game = g_game, keep_page = g_page, keep_tab = g_ctl_tab;
    launcher_settings_t s0, s;
    int g, i;
    snap_settings(&s0);

    /* 1. nicht auf Tools */
    loctab_set_game(LGAME_SB);
    show_page(P_TOOLS);
    pump();
    if (g_page == P_TOOLS || w882_shown(ID_NAV0 + P_TOOLS)) {
        _snprintf_s(why, sizeof why, _TRUNCATE, "1 SB: Seite Tools da (Seite %d)", g_page);
    }
    for (g = 0; g < 2 && !why[0]; g++) {
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        for (i = 0; i < (int)(sizeof kRc / sizeof kRc[0]) && !why[0]; i++) {
            const uictl_t *u = ui_find(kRc[i]);
            if (!u || u->page != P_CTRL || ui_visible_on(u, P_TOOLS)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "1 %s: Element %d auf Tools/nicht Steuerung", g ? "LoC" : "SB",
                            kRc[i]);
            }
        }
    }

    /* 2. Unterpunkte der Steuerung */
    for (g = 0; g < 2 && !why[0]; g++) {
        const char *gn = g ? "LoC" : "SB";
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        on_command(ID_NAV0 + P_CTRL, BN_CLICKED);
        pump();
        if (g_page != P_CTRL || g_ctl_tab != 0 || !w882_shown(ID_NAVSUB_CTL0) || !w882_shown(ID_NAVSUB_CTL0 + 1)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "2 %s: Steuerung Seite %d Reiter %d, Unterpunkte %d/%d", gn, g_page,
                        g_ctl_tab, w882_shown(ID_NAVSUB_CTL0), w882_shown(ID_NAVSUB_CTL0 + 1));
            break;
        }
        for (i = 0; i < (int)(sizeof kRc / sizeof kRc[0]) && !why[0]; i++) {
            if (w882_shown(kRc[i])) _snprintf_s(why, sizeof why, _TRUNCATE, "2 %s: Controller zeigt %d", gn, kRc[i]);
        }
        if (!why[0] && (!w882_shown(ID_CTRL_BIND) || !w882_shown(ID_KEYS))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "2 %s: Controller ohne Belegen/Uebersicht", gn);
        }
        if (why[0]) break;
        on_command(ID_NAVSUB_CTL0 + 1, BN_CLICKED);
        pump();
        if (g_page != P_CTRL || g_ctl_tab != 1) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "2 %s: Replay camera Seite %d Reiter %d", gn, g_page, g_ctl_tab);
            break;
        }
        for (i = 0; i < (int)(sizeof kRc / sizeof kRc[0]) && !why[0]; i++) {
            if (!w882_shown(kRc[i])) _snprintf_s(why, sizeof why, _TRUNCATE, "2 %s: Replay camera ohne %d", gn, kRc[i]);
        }
        for (i = 0; i < (int)(sizeof kCt / sizeof kCt[0]) && !why[0]; i++) {
            if (w882_shown(kCt[i])) _snprintf_s(why, sizeof why, _TRUNCATE, "2 %s: Replay camera zeigt %d", gn, kCt[i]);
        }
        if (!why[0] && !w882_shown(ID_NAVSUB_CTL0)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "2 %s: Unterpunkt Controller fehlt", gn);
        }
        if (!why[0]) { /* Elternpunkt = Controller */
            on_command(ID_NAV0 + P_CTRL, BN_CLICKED);
            pump();
            if (g_ctl_tab != 0 || w882_shown(ID_RCAM_ON) || !w882_shown(ID_CTRL_BIND)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "2 %s: Elternpunkt -> Reiter %d", gn, g_ctl_tab);
            }
        }
        if (!why[0]) { /* andere Seite: Unterpunkte weg */
            show_page(P_AUDIO);
            pump();
            if (ui_visible_on(ui_find(ID_NAVSUB_CTL0 + 1), P_AUDIO) && !motion_nav_visible(NG_CTL)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "2 %s: Unterpunkte auf Audio", gn);
            }
        }
    }

    /* 3. Gruppe der Belegungsliste */
    if (!why[0]) {
        int n6 = 0;
        for (i = 0; i < LCTRL_ELEM_N; i++) {
            const char *k = kCtrlElems[i].key;
            int want = strcmp(k, "replay_freecam") == 0 || strncmp(k, "rcam_", 5) == 0;
            if ((lctrl_elem_group(i) == BIND_GRP_RCAM) != want) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "3: Gruppe %s = %d", k, lctrl_elem_group(i));
                break;
            }
            n6 += want;
        }
        if (!why[0] && (n6 != 22 || lctrl_elem_group(lctrl_bind_elem_index("replay_pause")) != 5 ||
                        BIND_GRP_RCAM >= LCTRL_GROUP_N)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "3: Gruppe Replay camera %d Aktionen", n6);
        }
    }

    /* 4. Belegung aus dem Profil */
    if (!why[0]) {
        rcam_keys_from_text(""); /* Standard */
        rcam_card_text(t, sizeof t);
        if (!strstr(rcam_keys_of("replay_freecam"), "F7") || !strstr(t, "F7") || !strstr(rcam_keys_of("rcam_forward"), "W")) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "4: Standard '%s' / '%s'", rcam_keys_of("replay_freecam"), t);
        }
    }
    if (!why[0]) {
        rcam_keys_from_text("replay_freecam = KEY:F9\nrcam_forward = KEY:I\n");
        rcam_card_text(t, sizeof t);
        if (!strstr(rcam_keys_of("replay_freecam"), "F9") || strstr(rcam_keys_of("replay_freecam"), "F7") ||
            !strstr(t, "F9") || strstr(t, "F7") || strcmp(rcam_keys_of("rcam_forward"), "I") != 0 ||
            !strstr(rcam_keys_of("rcam_back"), "S")) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "4: umbelegt '%s' / '%s' / '%s'", rcam_keys_of("replay_freecam"),
                        rcam_keys_of("rcam_forward"), t);
        }
        rcam_keys_refresh();
    }

    /* 5. Werte */
    if (!why[0]) {
        launcher_settings_t d;
        lcfg_defaults(&d);
        if (d.replay_freecam != 1) strcpy_s(why, sizeof why, "5: Spieler-Standard nicht an (Nutzer 13.12.)");
    }
    if (!why[0]) {
        s = s0;
        s.replay_freecam = 1;
        s.replay_freecam_speed = 25;
        s.replay_freecam_damp = 600;
        s.replay_freecam_fov_min = 5;
        s.replay_freecam_fov_max = 120;
        s.replay_dof = 2;
        s.replay_dof_focus = 60;
        s.replay_dof_strength = 75;
        ui_from_settings(&s);
        snap_settings(&s);
        if (!s.replay_freecam || s.replay_freecam_speed != 25 || s.replay_freecam_damp != 600 ||
            s.replay_freecam_fov_min != 5 || s.replay_freecam_fov_max != 120 || s.replay_dof != 2 ||
            s.replay_dof_focus != 60 || s.replay_dof_strength != 75) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "5: Werte %d %d %d %d-%d %d %d %d", s.replay_freecam,
                        s.replay_freecam_speed, s.replay_freecam_damp, s.replay_freecam_fov_min, s.replay_freecam_fov_max,
                        s.replay_dof, s.replay_dof_focus, s.replay_dof_strength);
        }
    }

    /* 6. Texte */
    if (!why[0]) {
        static const char *const keys[] = { "gui.ctl_tab_main", "gui.ctl_tab_rcam", "gui.rcam_title", "gui.rcam_on",
                                            "gui.rcam_txt", "gui.rcam_note", "gui.rcam_keys_title", "gui.rcam_bind",
                                            "gui.rcam_k_onoff", "gui.rcam_k_move", "gui.rcam_k_zoom", "gui.rcam_k_pad",
                                            "gui.bind_grp6", "gui.exp_tip_rcam" };
        int l;
        for (l = 0; l < 2 && !why[0]; l++) {
            sb_lang_set(l ? "de" : "en");
            for (i = 0; i < (int)(sizeof keys / sizeof keys[0]) && !why[0]; i++) {
                const char *v = LT(keys[i]);
                if (!v[0] || strcmp(v, keys[i]) == 0 || strstr(v, "F7") || strstr(v, " we ") || strstr(v, "We ")) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "6: Text %s (%s)", keys[i], l ? "DE" : "EN");
                }
            }
            if (!why[0] && !strstr(LT("gui.rcam_txt"), "%s")) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "6: Kartentext ohne Taste (%s)", l ? "DE" : "EN");
            }
        }
        sb_lang_set("en");
    }

    ui_from_settings(&s0);
    g_ctl_tab = keep_tab;
    loctab_set_game(keep_game);
    show_page(keep_page);
    ui_refresh_visibility();
    if (!why[0]) {
        GT_OK("74ab W882 REPLAY-KAMERA (nicht auf Tools; Steuerung > Controller/Replay camera beide Spiele, Elternpunkt; "
              "Gruppe Replay camera 22 Aktionen; Kartentext/Tasten aus dem Profil, umbelegt F9; Werte; Texte EN/DE)");
    } else {
        GT_FAIL("74ab W882 REPLAY-KAMERA", "%s", why);
    }
}
