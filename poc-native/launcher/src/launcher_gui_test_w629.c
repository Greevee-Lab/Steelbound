/* launcher_gui_test_w629.c - W629 LAUNCHER-REVIEW: GUI-Selbsttest (Fall 74o). Laeuft im offenen Test-Fenster
 * (ausserhalb des Bildschirms, ohne Fokus), nur Fixtures (keine Spieldaten, Temp-Dateien). Prueft:
 *  1 Karte Multiplayer (LoC > Spielen) kompakt: genau ein Knopf im Kopf (ohne Konto "Create account ...", sonst
 *    "Multiplayer ..."), Punktzeile kurz, Karte 104 hoch
 *  3 alle Auswahllisten aller Seiten (SB + LoC) gleich hoch (Common Controls setzten nach CB_SETDROPPEDWIDTH die
 *    Feldhoehe zurueck; LoC-Netz 28, Packs-Kategorien 23)
 *  4 Tastenuebersicht: Belegung als lokalisierter Nutzertext (keine Kommentare, keine W-Nummern, keine Rohquellen)
 *  5 Ersteinrichtung: Frage "Original-Controller einrichten?" (Regel, Kette nach der Netzwerkstatistik, Nicht jetzt
 *    gemerkt, Anleitung -> Seite Steuerung)
 *  6 50-Hz-Tempo ausgeblendet (beide Spiele), Wert immer 30; Ton-Regler in einer Reihe
 *  8 Netzwerk-Karte: Reiter Network | Rollback | Lockstep | Lobby & chat, Optionen je Modus, Kopf ohne Ueberlappung
 * (2 Solo test unter Tools: Fall 65d; 7 Music: Fall 74n; 9 Testpartner: loctp; 10 ESC: render_selftest OVLLOCK) */
#include "launcher_gui_int.h"

static int w629_rect(int id, RECT *r)
{
    HWND h = ctl(id);
    if (!h || !GetWindowRect(h, r)) {
        memset(r, 0, sizeof *r);
        return 0;
    }
    return 1;
}

/* 3: alle sichtbaren Auswahllisten des Hauptfensters auf der aktuellen Seite gleich hoch wie ref (erste = ref) */
static int w629_combos_same(int *ref, char *why, size_t cap, const char *where)
{
    int i, n = 0;
    for (i = 0; i < g_ui_n; i++) {
        uictl_t *u = &g_ui[i];
        int h;
        if ((u->kind != K_COMBO && u->kind != K_COMBOEDIT) || !u->h || u->parent != g_hwnd || !IsWindowVisible(u->h)) {
            continue;
        }
        h = combo_field_h(u->h);
        if (*ref < 0) {
            *ref = h;
        }
        if (h != *ref) {
            _snprintf_s(why, cap, _TRUNCATE, "W629 3 %s: Auswahl %d Feldhoehe %d statt %d", where, u->id, h, *ref);
            return -1;
        }
        n++;
    }
    return n;
}

/* Layout-Pruefer: sichtbare Elemente der Seite (ohne Kopf/Fusszeile/Leiste) ueberlappen sich nicht und enden vor der
 * Fusszeile. Rueckgabe Anzahl geprueft, -1 = Fehler (why). */
static int w629_ctl_audited(const uictl_t *u)
{
    return u->h && u->parent == g_hwnd && u->page >= 0 && u->kind != K_NAV && IsWindowVisible(u->h);
}
static int w629_overlap_audit(char *why, size_t cap, const char *where)
{
    RECT foot;
    int i, j, n = 0;
    w629_rect(ID_SAVE, &foot);
    for (i = 0; i < g_ui_n; i++) {
        uictl_t *a = &g_ui[i];
        RECT ra;
        if (!w629_ctl_audited(a)) continue;
        GetWindowRect(a->h, &ra);
        InflateRect(&ra, -1, -1);
        n++;
        if (foot.top > 0 && ra.bottom > foot.top - 2) {
            _snprintf_s(why, cap, _TRUNCATE, "W629 Layout %s: Element %d ragt in die Fusszeile", where, a->id);
            return -1;
        }
        for (j = i + 1; j < g_ui_n; j++) {
            uictl_t *b = &g_ui[j];
            RECT rb, x;
            if (!w629_ctl_audited(b)) continue;
            GetWindowRect(b->h, &rb);
            InflateRect(&rb, -1, -1);
            if (IntersectRect(&x, &ra, &rb)) {
                _snprintf_s(why, cap, _TRUNCATE, "W629 Layout %s: Elemente %d und %d ueberlappen", where, a->id, b->id);
                return -1;
            }
        }
    }
    return n;
}

/* alle Seiten (und Unterseiten) eines Spiels pruefen; Graphics > Advanced zusaetzlich gegen die Karten des Spiels,
 * Multiplayer-Unterseiten: Inhalt <= Karte */
static int w629_audit_game(int game, char *why, size_t cap, const char *tag)
{
    static const int kP[] = { P_PLAY, P_DISPLAY, P_GFX, P_PACKS, P_IFACE, P_CTRL, P_AUDIO, P_MUSIC, P_LNET, P_TOOLS, P_EXTRAS,
                              P_ADV, P_LSET, P_ALPHA }; /* W632: + Test tools (LoC ohne Teststart); W666: + Extras (nur SB) */
    int p, total = 0;
    loctab_set_game(game);
    for (p = 0; p < (int)(sizeof kP / sizeof kP[0]) && !why[0]; p++) {
        int sub, nsub = kP[p] == P_GFX ? GFX_NTAB : kP[p] == P_DISPLAY ? DISP_NTAB /* W632 */
                      : (kP[p] == P_LNET && game == LGAME_LOC) ? 4 : 1;
        if ((kP[p] == P_LNET || kP[p] == P_TOOLS) && game != LGAME_LOC) continue;
        if (kP[p] == P_EXTRAS && game == LGAME_LOC) continue; /* W666 */
        for (sub = 0; sub < nsub && !why[0]; sub++) {
            char wh[96];
            int n;
            if (kP[p] == P_GFX) {
                gfx_tab_open(sub);
            } else if (kP[p] == P_DISPLAY) {
                disp_tab_open(sub); /* W632: Display / Advanced */
            } else if (kP[p] == P_LNET) {
                mp_nav_sub(sub);
            } else {
                show_page(kP[p]);
            }
            pump();
            _snprintf_s(wh, sizeof wh, _TRUNCATE, "%s %s Seite %d/%d", tag, game == LGAME_LOC ? "LoC" : "SB", kP[p], sub);
            n = w629_overlap_audit(why, cap, wh);
            if (n > 0) total += n;
            if (!why[0] && kP[p] == P_GFX && sub == 1 && gfx_adv_layout_check())
                _snprintf_s(why, cap, _TRUNCATE, "W629 Layout %s: Graphics > Advanced %s", wh, gfx_adv_layout_check());
            if (!why[0] && kP[p] == P_DISPLAY && disp_layout_check()) /* W632: Breitbild; W635: + Cockpit-Ansicht */
                _snprintf_s(why, cap, _TRUNCATE, "W632 Layout %s: Display %s", wh, disp_layout_check());
            if (!why[0] && w635_page_check()) /* W635: keine entfernten Elemente, kein Knopf mit Pfeil-Verweis */
                _snprintf_s(why, cap, _TRUNCATE, "W635 Layout %s: %s", wh, w635_page_check());
            if (!why[0] && kP[p] == P_LNET && sub < 3) {
                int cb, kb, li;
                char keep[8];
                strcpy_s(keep, sizeof keep, sb_lang_code());
                for (li = 0; li < 2 && !why[0]; li++) {
                    sb_lang_set(li ? "de" : "en");
                    lnet_sub_bounds(sub, &cb, &kb);
                    if (cb > kb) /* W658: Grenze inkl. Platz fuer "Restore defaults" am Kartenende (Knopf ab Ende - 40) */
                        _snprintf_s(why, cap, _TRUNCATE, "W629 Layout %s %s: Inhalt bis %d, Grenze %d", wh,
                                    li ? "de" : "en", cb, kb);
                }
                sb_lang_set(keep);
            }
        }
    }
    if (game == LGAME_LOC) mp_nav_sub(MPS_MATCH);
    disp_tab_open(0); /* W632 */
    return total;
}

__declspec(noinline) void w629_gui_selftest(int *pass, int *fail)
{
    char why[400] = "", tmp[1024], cfg[1200], keep_ucfg[1200], t[4096];
    int keep_game = g_game, keep_page = g_page, keep_tab = g_lnet_tab, nm0 = netm_get();
    int keep_ask = g_upd_ask, keep_sbc = g_s.sbc_usb;
    int keep_nopen = g_nrq_open, keep_ncfg = g_nrq_cfg, keep_nnow = g_nrq_asked_now;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(cfg, sizeof cfg, _TRUNCATE, "%sw629_user_%lu.cfg", tmp, GetCurrentProcessId());
    strcpy_s(keep_ucfg, sizeof keep_ucfg, g_ucfg_test);

    /* --- 1: Karte Multiplayer kompakt, ein Knopf --- */
    {
        const uictl_t *ua;
        loctab_set_game(LGAME_LOC);
        acc_fixture(1, 0, 0, 0, 0);
        show_page(P_PLAY);
        pump();
        ua = ui_find(ID_LOC_MP_ACC);
        if (!ua || !IsWindowVisible(ctl(ID_LOC_MP_ACC)) || ui_find(2909)) /* W635: "Multiplayer ..." (2909) entfernt */
            _snprintf_s(why, sizeof why, _TRUNCATE, "W629 1 ohne Konto: Kontoknopf %d, alter Sprung %d (erwartet 1/0)",
                        IsWindowVisible(ctl(ID_LOC_MP_ACC)), ui_find(2909) != NULL);
        else if (ua->x + ua->w != LOC_NET_X + LOC_NET_W - 18)
            strcpy_s(why, sizeof why, "W629 1: Kontoknopf nicht rechts im Kartenkopf");
        if (!why[0]) {
            acc_fixture(1, 1, 1, 1, 0);
            show_page(P_PLAY);
            pump();
            if (IsWindowVisible(ctl(ID_LOC_MP_ACC)))
                strcpy_s(why, sizeof why, "W629 1 mit Konto: Kontoknopf noch sichtbar (W635: Karte ohne Sprung)");
        }
        if (!why[0]) {
            int li;
            for (li = 0; li < 2 && !why[0]; li++) {
                sb_lang_set(li ? "de" : "en");
                if (strlen(LT("gui.mp_dot_none")) > 30 || strstr(LT("gui.mp_dot_none"), "Multiplayer") ||
                    !ui_text_fits(F_SMALL, LT("gui.mp_dot_lan"), LOC_NET_X + 18, LOC_NET_Y + MP_CARD_L1, LOC_NET_W - 36, 22, 1) ||
                    !ui_text_fits(F_BODY, LT("gui.acc_mp_new"), 0, 0, MP_CARD_BTN_W - 16, 26, 1))
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W629 1 %s: Texte zu lang", li ? "de" : "en");
            }
            sb_lang_set("en");
        }
        if (!why[0] && LOC_NET_H > 110)
            _snprintf_s(why, sizeof why, _TRUNCATE, "W629 1: Karte %d hoch", LOC_NET_H);
    }

    /* --- 3: Auswahllisten einheitlich hoch (alle Seiten, beide Spiele, alle Reiter/Unterpunkte) --- */
    if (!why[0]) {
        static const int kPages[] = { P_DISPLAY, P_GFX, P_PACKS, P_CTRL, P_AUDIO, P_MUSIC, P_IFACE, P_EXTRAS, P_ADV, P_LNET,
                                      P_LSET }; /* W666: + Extras (nur SB) */
        int g, p, ref = -1, total = 0;
        for (g = 0; g < 2 && !why[0]; g++) {
            loctab_set_game(g ? LGAME_LOC : LGAME_SB);
            for (p = 0; p < (int)(sizeof kPages / sizeof kPages[0]) && !why[0]; p++) {
                int sub, nsub = kPages[p] == P_GFX ? GFX_NTAB : kPages[p] == P_LNET ? 5 /* LNET 4 = Match */
                              : kPages[p] == P_DISPLAY ? DISP_NTAB : 1; /* W632: Display > Advanced */
                if ((kPages[p] == P_LNET && !g) || (kPages[p] == P_EXTRAS && g)) {
                    continue;
                }
                for (sub = 0; sub < nsub && !why[0]; sub++) {
                    char wh[64];
                    int n;
                    show_page(kPages[p]);
                    if (kPages[p] == P_GFX) {
                        gfx_tab_open(sub);
                    } else if (kPages[p] == P_DISPLAY) {
                        disp_tab_open(sub); /* W632 */
                    } else if (kPages[p] == P_LNET) {
                        lnet_tab_pick(sub);
                    }
                    pump();
                    _snprintf_s(wh, sizeof wh, _TRUNCATE, "%s Seite %d/%d", g ? "LoC" : "SB", kPages[p], sub);
                    n = w629_combos_same(&ref, why, sizeof why, wh);
                    if (n > 0) {
                        total += n;
                    }
                }
            }
        }
        if (!why[0] && (ref < 10 || total < 40))
            _snprintf_s(why, sizeof why, _TRUNCATE, "W629 3: zu wenige Listen gemessen (%d, Hoehe %d)", total, ref);
        disp_tab_open(0); /* W632 */
        if (!why[0])
            printf("     (W629 3: %d Auswahllisten, Feldhoehe %d px)\n", total, ref);
        lnet_tab_pick(keep_tab);
    }

    /* --- 4: Tastenuebersicht als Nutzertext --- */
    if (!why[0]) {
        static const char kProf[] = "# default_full - Standardbelegung mit Taste fuer JEDE Aktion (W431), Tastatur + Maus.\n"
                                    "# Basis = keyboard_default (alle dortigen Belegungen unveraendert)\n"
                                    "[buttons]\nbi0 = KEY:SPACE, MOUSE:LEFT\nbi3 = KEY:SHIFT+KEY:DELETE\n"
                                    "[axes]\naim_x = MOUSE:X\n";
        static char html[393216];
        int li, n;
        for (li = 0; li < 2 && !why[0]; li++) {
            char want[200];
            sb_lang_set(li ? "de" : "en");
            n = ctrl_profile_pretty("default_full", kProf, t, sizeof t);
            _snprintf_s(want, sizeof want, _TRUNCATE, "%s / %s\t%s", li ? "Leertaste" : "Space", LT("gui.svg_m_left"), LT("bind.bi0"));
            if (n < 3 || !strstr(t, LT("gui.prof_d_default_full")) /* + Client-Aktionen mit eingebauter Vorgabe */ || !strstr(t, LT("bind.bi3")) || !strstr(t, " + ") ||
                strchr(t, '#') || strstr(t, "W431") || strstr(t, "bi0") || strstr(t, "KEY:") || strstr(t, "MOUSE:") ||
                strstr(t, "unveraendert") || !strstr(t, LT("bind.aim_x")))
                _snprintf_s(why, sizeof why, _TRUNCATE, "W629 4 %s: %d Zeilen, Text '%.300s'", li ? "de" : "en", n, t);
            if (!why[0] && !strstr(t, want) && !strstr(t, LT("bind.bi0")))
                _snprintf_s(why, sizeof why, _TRUNCATE, "W629 4 %s: Zeile Hauptwaffe fehlt", li ? "de" : "en");
            if (!why[0] && li == 0)
                printf("     (W629 4: %.160s)\n", t);
        }
        if (!why[0]) { /* eigenes Profil: eigene Beschreibung; leeres Profil: Hinweis */
            ctrl_profile_pretty("user_meins", "[buttons]\nbi1 = KEY:F\n", t, sizeof t);
            if (!strstr(t, LT("gui.prof_d_user")))
                strcpy_s(why, sizeof why, "W629 4: eigenes Profil ohne Beschreibung");
            if (!why[0] && (ctrl_profile_pretty("user_leer", "# nur Kommentar\n", t, sizeof t) < 0 || strchr(t, '#') ||
                            !strstr(t, LT("gui.prof_d_user"))))
                strcpy_s(why, sizeof why, "W629 4: Profil nur mit Kommentar zeigt Rohtext");
        }
        if (!why[0]) { /* Browser-Export: keine rohen Kommentare mehr */
            keyshtml_build(LT("gui.keys_memo"), "default_full", kProf, NULL, LT("gui.mouse_abs"), 4, "", "", "", html,
                           sizeof html);
            if (strstr(html, "W431") || strstr(html, "Standardbelegung mit Taste"))
                strcpy_s(why, sizeof why, "W629 4: Browser-Export zeigt Profilkommentare");
        }
        sb_lang_set("en");
    }

    /* --- 5: Ersteinrichtung "Original-Controller einrichten?" --- */
    if (!why[0]) {
        write_file(cfg, "[display]\nwidth=1280\n");
        strcpy_s(g_ucfg_test, sizeof g_ucfg_test, cfg);
        g_sbcq_test = 1;
        loctab_set_game(LGAME_SB);
        show_page(P_PLAY);
        if (!sbcq_should_ask(0, 0, 0, 0) || sbcq_should_ask(1, 0, 0, 0) || sbcq_should_ask(0, 1, 0, 0) ||
            sbcq_should_ask(0, 0, 1, 0) || sbcq_should_ask(0, 0, 0, 1))
            strcpy_s(why, sizeof why, "W629 5: Regel sbcq_should_ask");
        if (!why[0]) { /* nach der Netzwerkstatistik: erst deren Antwort, dann diese Frage */
            sbcq_load();
            g_upd_ask = 0;
            g_s.sbc_usb = 0;
            g_sbcq_asked_now = 0;
            g_nrq_open = 1;
            sbcq_eval();
            if (g_sbcq_open || g_sbcq_cfg)
                strcpy_s(why, sizeof why, "W629 5: Frage waehrend der Netzwerkstatistik offen");
            g_nrq_open = 0;
            g_nrq_asked_now = 1;
            nrq_eval(); /* Netzwerkstatistik erledigt -> Controller-Frage */
            pump();
            if (!why[0] && (!g_sbcq_open || !IsWindowVisible(ctl(ID_SBCQ_YES)) || !IsWindowVisible(ctl(ID_SBCQ_NO)) ||
                            IsWindowVisible(ctl(ID_START_BIG))))
                _snprintf_s(why, sizeof why, _TRUNCATE,
                            "W629 5: Frage nicht offen bzw. Seite nicht verdeckt (offen %d cfg %d sbc %d shot %d ja %d nein %d start %d)",
                            g_sbcq_open, g_sbcq_cfg, g_s.sbc_usb, g_o.shot, IsWindowVisible(ctl(ID_SBCQ_YES)),
                            IsWindowVisible(ctl(ID_SBCQ_NO)), IsWindowVisible(ctl(ID_START_BIG)));
        }
        if (!why[0]) { /* Nicht jetzt: gemerkt, naechster Start fragt nicht */
            on_command(ID_SBCQ_NO, BN_CLICKED);
            pump();
            gt_read(cfg, t, sizeof t);
            if (g_sbcq_open || !strstr(t, "launcher_sbc_ask=1") || IsWindowVisible(ctl(ID_SBCQ_NO)))
                strcpy_s(why, sizeof why, "W629 5: Nicht jetzt nicht gemerkt");
            g_sbcq_asked_now = 0;
            sbcq_load();
            sbcq_eval();
            if (!why[0] && (g_sbcq_cfg != 1 || g_sbcq_open))
                strcpy_s(why, sizeof why, "W629 5: fragt nach Nicht jetzt erneut");
        }
        if (!why[0]) { /* Anleitung: Seite Steuerung (Anleitung nur geschrieben, nie geoeffnet) */
            write_file(cfg, "[display]\nwidth=1280\n");
            sbcq_load();
            g_sbcq_asked_now = 0;
            sbcq_eval();
            on_command(ID_SBCQ_YES, BN_CLICKED);
            pump();
            gt_read(cfg, t, sizeof t);
            if (g_sbcq_open || g_page != P_CTRL || !strstr(t, "launcher_sbc_ask=1"))
                _snprintf_s(why, sizeof why, _TRUNCATE, "W629 5: Anleitung -> Seite %d", g_page);
        }
        if (!why[0]) { /* eingerichteter Controller: keine Frage */
            write_file(cfg, "[display]\nwidth=1280\n");
            sbcq_load();
            g_sbcq_asked_now = 0;
            g_s.sbc_usb = 1;
            sbcq_eval();
            if (g_sbcq_open)
                strcpy_s(why, sizeof why, "W629 5: Frage trotz eingerichtetem Controller");
        }
        if (!why[0]) {
            int li;
            for (li = 0; li < 2 && !why[0]; li++) {
                sb_lang_set(li ? "de" : "en");
                if (!strstr(LT("gui.sbcq_text"), "Zadig") || !strstr(LT("gui.sbcq_title"), "Battalion") ||
                    strstr(LT("gui.sbcq_text"), "W6"))
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W629 5 %s: Texte", li ? "de" : "en");
            }
            sb_lang_set("en");
        }
        g_sbcq_open = 0;
        g_sbcq_test = 0;
        g_sbcq_asked_now = 1;
        g_s.sbc_usb = keep_sbc;
        g_upd_ask = keep_ask;
        g_nrq_open = keep_nopen;
        g_nrq_cfg = keep_ncfg;
        g_nrq_asked_now = keep_nnow;
        strcpy_s(g_ucfg_test, sizeof g_ucfg_test, keep_ucfg);
        u8_DeleteFile(cfg);
        ui_refresh_visibility();
    }

    /* --- 6: 50-Hz-Tempo ausgeblendet, Wert 30; Ton-Regler in einer Reihe --- */
    if (!why[0]) {
        int g;
        for (g = 0; g < 2 && !why[0]; g++) {
            launcher_settings_t s = g_s;
            RECT r0, rk;
            int k;
            loctab_set_game(g ? LGAME_LOC : LGAME_SB);
            show_page(P_AUDIO);
            pump();
            s.game_tick = 25;
            ui_from_settings(&s);
            ui_to_settings(&s);
            if (IsWindowVisible(ctl(ID_PAL50)) || s.game_tick != 30)
                _snprintf_s(why, sizeof why, _TRUNCATE, "W629 6 %s: 50 Hz sichtbar bzw. Takt %d", g ? "LoC" : "SB", s.game_tick);
            w629_rect(kVolId[0], &r0);
            for (k = 1; k < 4 && !why[0]; k++) {
                w629_rect(kVolId[k], &rk);
                if (rk.top != r0.top || rk.left <= r0.left || !IsWindowVisible(ctl(kVolId[k])))
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W629 6: Regler %d nicht in einer Reihe", k);
                r0 = rk;
            }
        }
        if (!why[0]) {
            int li, k;
            for (li = 0; li < 2 && !why[0]; li++) {
                sb_lang_set(li ? "de" : "en");
                for (k = 0; k < 4 && !why[0]; k++) {
                    if (!ui_text_fits(F_SMALL, LT(kVolKey[k]), AUD_VOL_X(k), AUD_VOL_Y, AUD_VOL_LW, 30, 1))
                        _snprintf_s(why, sizeof why, _TRUNCATE, "W629 6 %s: '%s' passt nicht", li ? "de" : "en", LT(kVolKey[k]));
                }
            }
            sb_lang_set("en");
        }
    }

    /* --- 8: Netzwerk-Karte nach Modus --- */
    if (!why[0]) {
        static const struct { int tab, id; } kOn[] = {
            { 0, ID_LNET_RB }, { 0, ID_LNET_NETREP }, { 0, ID_LNET_HOSTMIG }, { 0, ID_LNET_MENUOV },
            { 3, ID_LNET_OWN }, { 3, ID_LOC_SMOOTH }, { 3, ID_LNET_LOWD },
            { 2, ID_LNET_LSCU }, { 2, ID_LNET_LSCALM }, { 2, ID_LNET_LSHOLD }, { 2, ID_LNET_LSIL },
            { 1, ID_LNET_MODE }, { 1, ID_LNET_CHAT },
        };
        /* W629 (Nutzer 30.11. "situativer 4. Reiter furchtbar"): Unterseiten der Leiste statt Reiter. Spalte .tab hier =
         * Unterseite (MPS_*): Match (Verbindung, Konto, eigene Lobbys), Network (Netzmodus, Rollback, Lockstep),
         * Lobby & chat (Chat, Chat privacy fest). Reiter nie sichtbar. */
        static const struct { int sub, id; } kSub[] = {
            { MPS_MATCH, ID_LNET_KIND }, { MPS_MATCH, ID_LNET_MODE }, { MPS_MATCH, ID_LNET_CLIP },
            { MPS_NET, ID_LNET_RB }, { MPS_NET, ID_LNET_OWN }, { MPS_NET, ID_LOC_SMOOTH }, { MPS_NET, ID_LNET_LSCU },
            { MPS_NET, ID_LNET_LSIL }, { MPS_NET, ID_LNET_NETREP },
            { MPS_LOBBY, ID_LNET_CHAT }, { MPS_LOBBY, ID_LNET_MENUBG }, { MPS_LOBBY, ID_LNET_PRIV },
        };
        int sub, k;
        (void)kOn;
        loctab_set_game(LGAME_LOC);
        acc_fixture(1, 1, 1, 1, 0);
        for (sub = 0; sub < 3 && !why[0]; sub++) {
            on_command(sub == MPS_NET ? ID_NAVSUB_NET : sub == MPS_LOBBY ? ID_NAVSUB_LOBBY : ID_NAVSUB_MATCH, BN_CLICKED);
            pump();
            if (g_page != P_LNET || mp_sub_cur() != sub || !IsWindowVisible(ctl(ID_LNET_RESET)) ||
                IsWindowVisible(ctl(ID_LNET_TAB0)) || IsWindowVisible(ctl(ID_LNET_TAB1)) || IsWindowVisible(ctl(ID_LNET_TAB2)) ||
                IsWindowVisible(ctl(ID_LNET_TAB3)))
                _snprintf_s(why, sizeof why, _TRUNCATE, "W629 8 Unterseite %d: Seite/Reiter/Standard-Knopf", sub);
            for (k = 0; k < (int)(sizeof kSub / sizeof kSub[0]) && !why[0]; k++) {
                if ((IsWindowVisible(ctl(kSub[k].id)) != FALSE) != (kSub[k].sub == sub))
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W629 8 Unterseite %d: Element %d sichtbar=%d", sub, kSub[k].id,
                                IsWindowVisible(ctl(kSub[k].id)));
            }
        }
        if (!why[0]) { /* Kontoseite als vierter Unterpunkt; Leiste passt ins Fenster */
            RECT ra, rw;
            on_command(ID_NAVSUB_ACC, BN_CLICKED);
            pump();
            w629_rect(ID_NAV0 + P_ADV, &ra);
            GetClientRect(g_hwnd, &rw);
            MapWindowPoints(g_hwnd, NULL, (POINT *)&rw, 2);
            if (mp_sub_cur() != MPS_ACC || !IsWindowVisible(ctl(ID_NAVSUB_ACC)) || !IsWindowVisible(ctl(ID_NAVSUB_LOBBY)) ||
                ra.bottom > rw.bottom - 2)
                _snprintf_s(why, sizeof why, _TRUNCATE, "W629 8: Kontoseite/Leiste (Advanced unten %ld, Fenster %ld)",
                            ra.bottom, rw.bottom);
            mp_nav_sub(MPS_MATCH);
        }
        if (!why[0]) { /* Netzmodus: erster Eintrag Auto (Standard) */
            wchar_t w0[80] = L"";
            char e0[160];
            SendMessageW(ctl(ID_LNET_RB), CB_GETLBTEXT, 0, (LPARAM)w0);
            w_to_u8(w0, e0, sizeof e0);
            if (strcmp(e0, LT("gui.lnet_nm_auto")) != 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "W629 8: erster Netzmodus '%s'", e0);
        }
        if (!why[0]) { /* Abschnittshinweise EN/DE einzeilig */
            int li;
            for (li = 0; li < 2 && !why[0]; li++) {
                sb_lang_set(li ? "de" : "en");
                RECT rr;
                int rk, rbad = 0;
                for (rk = 0; rk < 3; rk++) { /* W658: Regelfelder der Karte Netzmodus */
                    lnet_rule_rect(rk, &rr);
                    rbad |= !ui_text_fits(F_TINY, LT(lnet_rule_key(rk)), rr.left + 6, rr.top, rr.right - rr.left - 12, 22, 1);
                }
                if (rbad || /* W658: Kopfzeilen der Karten Lockstep/Rollback (Spaltenbreite) */
                    !ui_text_fits(F_TINY, LT("gui.lnet_ls_when"), CX0 + 18, 0, COLW - 36, 18, 1) ||
                    !ui_text_fits(F_TINY, LT("gui.lnet_rb_when"), COL2 + 18, 0, COLW - 36, 18, 1) ||
                    !ui_text_fits(F_TINY, LT("gui.lnet_intro"), CX0 + 18, 0, CW - 36 - 180 - 12, 28, 1))
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W629 8 %s: Abschnittshinweise zu lang", li ? "de" : "en");
            }
            sb_lang_set("en");
        }
        lnet_tab_pick(keep_tab);
    }

    /* --- Layout-Pruefer (Nutzer 30.11.): alle Seiten beider Spiele, beide Wechselrichtungen (SB -> LoC -> SB), in
     * den Fenstergroessen a/normal, b/normal und a/gross (Shots-Modus: nichts gespeichert) --- */
    if (!why[0]) {
        static const int kLay[3][2] = { { LLAY_A, LLAY_SZ_NORMAL }, { LLAY_B, LLAY_SZ_NORMAL }, { LLAY_A, LLAY_SZ_LARGE } };
        int id0 = g_lay.id, sz0 = g_lay.size, shot0 = g_o.shot, k, total = 0;
        char tag[32];
        g_o.shot = 2;
        for (k = 0; k < 3 && !why[0]; k++) {
            lay_switch(kLay[k][0], kLay[k][1]);
            pump();
            _snprintf_s(tag, sizeof tag, _TRUNCATE, "Layout %d/%d", kLay[k][0], kLay[k][1]);
            total += w629_audit_game(LGAME_SB, why, sizeof why, tag);
            if (!why[0]) total += w629_audit_game(LGAME_LOC, why, sizeof why, tag);
            if (!why[0]) total += w629_audit_game(LGAME_SB, why, sizeof why, tag); /* nach dem Wechsel LoC -> SB */
        }
        lay_switch(id0, sz0);
        g_o.shot = shot0;
        pump();
        if (!why[0]) printf("     (W629 Layout: %d Elemente auf allen Seiten/Unterseiten geprueft, ohne Ueberlappung)\n", total);
    }

    acc_fixture(1, 0, 0, 0, 0);
    on_command(ID_NETM0 + nm0, BN_CLICKED);
    loctab_set_game(keep_game);
    show_page(keep_page);
    if (!why[0]) {
        GT_OK("74o W629 LAUNCHER-REVIEW (Karte Multiplayer kompakt/ein Knopf, Auswahllisten aller Seiten gleich hoch, "
              "Tastenuebersicht als Nutzertext EN/DE, Ersteinrichtung Original-Controller, 50 Hz ausgeblendet, "
              "Netzwerk-Reiter nach Modus)");
    } else {
        GT_FAIL("74o W629 LAUNCHER-REVIEW", "%s", why);
    }
}
