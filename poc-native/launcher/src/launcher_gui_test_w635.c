/* launcher_gui_test_w635.c - W635 LAUNCHER-CLEAN2: GUI-Selbsttest (Fall 74r) und Seitenpruefung fuer den
 * Layout-Pruefer (Fall 74o). Laeuft im offenen Test-Fenster (ausserhalb des Bildschirms, ohne Fokus), nur Fixtures
 * (keine Spieldaten, keine Eingaben). Prueft:
 *  1 entfernte Elemente fehlen: Schalter "Show advanced settings", Sprungknoepfe "Use folder -> Advanced",
 *    "Choose steelnet ...", "Choose disc image ...", "Settings ..." (Multiplayer), "Multiplayer ..." (Karte)
 *  2 keine Querverweis-Knoepfe: kein sichtbarer Knopf mit Pfeil (U+2192) auf irgendeiner Seite (auch 74o)
 *  3 LoC > Advanced ohne leere Spalte: Disc links, Spielstaende & Daten rechts in derselben Zeile
 *  4 nichts doppelt/wirkungslos: VR-Karte und Cockpit-Ansicht nur bei SB, Cockpit-Ansicht nur auf Display > Advanced
 *  5 LoC-Disc-Text: kein "noch nicht startbar/in Entwicklung" (Zustand nur mit Notschalter), startbar = "Ready to play"
 *  6 Hinweistexte ohne Seitenverweise (EN/DE) */
#include "launcher_gui_int.h"

/* IDs der entfernten Elemente (W635): 2792 ID_SHOWADV, 1055 ID_PLAY_FOLDER, 2908 ID_MP_GOSET, 2909 ID_LOC_MP_GO,
 * 2920 ID_LOC_GATE_GO, 2921 ID_LOC_IMG_GO */
static const int kW635Gone[] = { 2792, 1055, 2908, 2909, 2920, 2921 };

/* Seitenpruefung fuer den Layout-Pruefer (74o): auf der aktuellen Seite kein entferntes Element und kein sichtbarer
 * Knopf mit Pfeil-Verweis. NULL = ok. */
const char *w635_page_check(void)
{
    static char why[200];
    int i;
    for (i = 0; i < (int)(sizeof kW635Gone / sizeof kW635Gone[0]); i++) {
        if (ui_find(kW635Gone[i])) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "entferntes Element %d vorhanden", kW635Gone[i]);
            return why;
        }
    }
    for (i = 0; i < g_ui_n; i++) {
        const uictl_t *u = &g_ui[i];
        char t[300];
        if (!u->h || u->parent != g_hwnd || u->kind >= K_EDIT || !IsWindowVisible(u->h)) {
            continue;
        }
        ui_gettext(u->h, t, sizeof t);
        if (strstr(t, "\xE2\x86\x92")) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Knopf %d mit Seitenverweis '%.60s'", u->id, t);
            return why;
        }
    }
    return NULL;
}

/* Text enthaelt einen der Seitenverweise? Rueckgabe Treffer oder NULL */
static const char *w635_ref_hit(const char *t)
{
    static const char *const kRef[] = {
        "under Advanced", "\xE2\x86\x92 Advanced", "on Play", "Play page", "more options", "see Display", "Display page",
        "Multiplayer \xE2\x80\xBA", "Tools \xE2\x80\xBA", "unter Erweitert", "\xE2\x86\x92 Erweitert", "auf Spielen",
        "Seite Spielen", "\xE2\x80\x9ESpielen\xE2\x80\x9C",
    };
    int i;
    for (i = 0; i < (int)(sizeof kRef / sizeof kRef[0]); i++) {
        if (strstr(t, kRef[i])) {
            return kRef[i];
        }
    }
    return NULL;
}

__declspec(noinline) void w635_gui_selftest(int *pass, int *fail)
{
    static const char *const kKeys[] = { "gui.loc_sum_none", "gui.rule_r1", "gui.rule_r3", "gui.rule_r22",
                                         "gui.fill_welcome", "gui.fill_setup", "cfg.no_xbe", "gui.live_sl_only",
                                         "gui.loc_solo_tip", "gui.pk_loc_note", "gui.loc_img_ok", "gui.loc_soon" };
    static const int kCam[] = { ID_CPERSP, ID_CPANINI, ID_CWIDTH };
    static const int kVr[] = { ID_VR, ID_VRPRESET, ID_VRRES };
    char why[300] = "", keep_lang[8], m[600];
    int keep_game = g_game, keep_page = g_page, keep_dt = g_disp_tab, g, k, li;
    const char *c;
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());

    /* 1 + 2: entfernte Elemente / Pfeil-Knoepfe auf allen Seiten beider Spiele (Details im Layout-Pruefer 74o) */
    for (g = 0; g < 2 && !why[0]; g++) {
        static const int kP[] = { P_PLAY, P_DISPLAY, P_GFX, P_PACKS, P_IFACE, P_CTRL, P_AUDIO, P_MUSIC, P_PHOTOS, P_LNET,
                                  P_TOOLS, P_EXTRAS, P_ADV, P_LSET }; /* W666: + Extras (nur SB); W929: + Photos */
        int p;
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        for (p = 0; p < (int)(sizeof kP / sizeof kP[0]) && !why[0]; p++) {
            if (((kP[p] == P_LNET || kP[p] == P_TOOLS) && !g) || (kP[p] == P_EXTRAS && g)) {
                continue;
            }
            show_page(kP[p]);
            pump();
            if ((c = w635_page_check()) != NULL) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W635 1/2 %s Seite %d: %s", g ? "LoC" : "SB", kP[p], c);
            }
        }
    }

    /* 3: LoC > Advanced - Disc links, Spielstaende & Daten rechts, gleiche Oberkante; Elemente in beiden Spalten */
    if (!why[0]) {
        const uictl_t *f = ui_find(ID_LOC_FOLDER), *im = ui_find(ID_LOC_IMAGE);
        int left = 0, right = 0, i;
        loctab_set_game(LGAME_LOC);
        show_page(P_ADV);
        pump();
        for (i = 0; i < g_ui_n; i++) {
            const uictl_t *u = &g_ui[i];
            if (!u->h || u->parent != g_hwnd || u->kind == K_NAV || u->page != P_ADV || !IsWindowVisible(u->h)) {
                continue;
            }
            if (u->x >= COL2) {
                right++;
            } else {
                left++;
            }
        }
        if (LOC_DATA_X != COL2 || LOC_DATA_Y != LOC_DISC_Y || !f || !im || f->x != COL2 + 18 || f->y != LOC_DATA_Y + 82 ||
            im->x != CX0 + 18 || !IsWindowVisible(f->h) || !left || !right) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W635 3 LoC Advanced: Daten %d/%d, Ordner %d/%d, Spalten %d/%d",
                        LOC_DATA_X, LOC_DATA_Y, f ? f->x : -1, f ? f->y : -1, left, right);
        }
    }

    /* 4: VR-Karte und Cockpit-Ansicht nur SB; Cockpit-Ansicht nur Display > Advanced */
    for (g = 0; g < 2 && !why[0]; g++) {
        int t;
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        for (t = 0; t < DISP_NTAB && !why[0]; t++) {
            disp_tab_open(t);
            pump();
            for (k = 0; k < 3 && !why[0]; k++) {
                int vr = IsWindowVisible(ctl(kVr[k])) != 0, cam = IsWindowVisible(ctl(kCam[k])) != 0;
                if (vr != (!g && t == 0) || cam != (!g && t == 1)) {
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W635 4 %s Display-Teil %d: VR %d=%d, Cockpit %d=%d",
                                g ? "LoC" : "SB", t, kVr[k], vr, kCam[k], cam);
                }
            }
        }
    }
    if (!why[0] && (c = disp_layout_check()) != NULL) {
        _snprintf_s(why, sizeof why, _TRUNCATE, "W635 4 Lage: %s", c);
    }
    for (g = 0; g < 2 && !why[0]; g++) { /* Graphics > Advanced: Cockpit & Monitor nur SB, Lage zu den Karten */
        static const int kCm[] = { ID_MONFX, ID_CHIDE, ID_XEXP_HUD };
        loctab_set_game(g ? LGAME_LOC : LGAME_SB);
        gfx_tab_open(1);
        pump();
        for (k = 0; k < 3 && !why[0]; k++) {
            int v = ui_visible_on(ui_find(kCm[k]), P_GFX);
            if (kCm[k] != ID_XEXP_HUD ? v != !g : (g && v)) { /* Kolben bei SB nur mit Abweichung */
                _snprintf_s(why, sizeof why, _TRUNCATE, "W635 4 %s Graphics > Advanced: Element %d sichtbar=%d",
                            g ? "LoC" : "SB", kCm[k], v);
            }
        }
        if (!why[0] && !ui_visible_on(ui_find(ID_GFX_LIGHT), P_GFX)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W635 4 %s: Weltbeleuchtung fehlt", g ? "LoC" : "SB");
        }
        if (!why[0] && (c = gfx_adv_layout_check()) != NULL) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W635 4 %s Graphics-Lage: %s", g ? "LoC" : "SB", c);
        }
    }
    gfx_tab_open(0);

    /* 5: LoC-Disc-Text (EN/DE) und Shot-Fixture */
    for (li = 0; li < 2 && !why[0]; li++) {
        lgame_img_t r;
        sb_lang_set(li ? "de" : "en");
        memset(&r, 0, sizeof r);
        r.kind = LGAME_IMG_LOC;
        r.title_id = LGAME_TID_LOC;
        r.startable = 0; /* nur Notschalter -DSB_LOC_PLAY=OFF bzw. SB_TEST_LOC_READY=0 */
        lgame_img_msg(&r, "", m, sizeof m);
        if (strstr(m, "development") || strstr(m, "Entwicklung") || strstr(m, "yet") || strstr(m, "noch nicht") ||
            strstr(LT("gui.loc_soon"), "development") || strstr(LT("gui.loc_soon"), "Entwicklung") ||
            strstr(LT("gui.loc_soon"), "soon") || strstr(LT("gui.loc_soon"), "Demn")) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W635 5 %s: veralteter LoC-Text '%.120s'", li ? "de" : "en", m);
        }
        r.startable = 1;
        lgame_img_msg(&r, "", m, sizeof m);
        if (!why[0]) {
            char want[300];
            _snprintf_s(want, sizeof want, _TRUNCATE, LT("gui.loc_img_ok_ready"), LGAME_TID_LOC);
            if (strcmp(m, want) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W635 5 %s: startbar '%.120s'", li ? "de" : "en", m);
            }
        }
    }
    /* Shot-Fixture (loctab_apply_state "loc_ok", startbar wie lgame_check_xbe): Beleg ui-shot nachher_loc_advanced_*
     * - hier nicht aufgerufen, weil der Zustand viele Sitzungswerte setzt (Stufe, Erstabfrage, Netz) */

    /* 6: Hinweistexte ohne Seitenverweise */
    for (li = 0; li < 2 && !why[0]; li++) {
        sb_lang_set(li ? "de" : "en");
        for (k = 0; k < (int)(sizeof kKeys / sizeof kKeys[0]) && !why[0]; k++) {
            if ((c = w635_ref_hit(LT(kKeys[k]))) != NULL) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W635 6 %s %s: Seitenverweis '%s'", li ? "de" : "en", kKeys[k], c);
            }
        }
    }

    sb_lang_set(keep_lang);
    ui_apply_language();
    loctab_set_game(keep_game);
    g_disp_tab = keep_dt;
    show_page(keep_page);
    if (!why[0]) {
        GT_OK("74r W635 LAUNCHER-CLEAN2 (Schalter Show advanced und Sprungknoepfe entfernt, keine Pfeil-Verweise, "
              "LoC-Advanced zweispaltig, VR/Cockpit-Ansicht nur SB, LoC-Disc-Text aktuell, Hinweise ohne Seitenverweis)");
    } else {
        GT_FAIL("74r W635 LAUNCHER-CLEAN2", "%s", why);
    }
}
