/* launcher_gui_music_test.inc - GUI-Selbsttest Musik (w601_music_gui_selftest, Fall 74n).
 * W939 V9: mechanisch aus launcher_gui_music.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_gui_music.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* ---- Selbsttest (Fall 74n) ---- */
__declspec(noinline) void w601_music_gui_selftest(int *pass, int *fail)
{
    char why[400] = "", tmp[1024], base[1100], lib[1200], f1[1200], f2[1200], f3[1200], keep_env[1200], msg[200];
    int keep_game = g_game, keep_page = g_page, keep_env_ok;
    launcher_settings_t s;
    ml_lib_t chk;
    keep_env_ok = u8_GetEnv("SB_MUSIC_LIB", keep_env, sizeof keep_env) > 0;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(base, sizeof base, _TRUNCATE, "%sw601_music_%lu", tmp, GetCurrentProcessId());
    CreateDirectoryA(base, NULL);
    _snprintf_s(lib, sizeof lib, _TRUNCATE, "%s\\music\\boombox.txt", base);
    _snprintf_s(f1, sizeof f1, _TRUNCATE, "%s\\a.wav", base);
    _snprintf_s(f2, sizeof f2, _TRUNCATE, "%s\\b.mp3", base);
    _snprintf_s(f3, sizeof f3, _TRUNCATE, "%s\\c.txt", base);
    { /* synthetische Koepfe (keine Tondaten) */
        static const char wav[16] = { 'R', 'I', 'F', 'F', 0x24, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ' };
        static const char id3[16] = { 'I', 'D', '3', 4, 0, 0, 0, 0, 0, 0x10, 's', 'y', 'n', 't', 'h', '.' };
        FILE *f;
        if (fopen_s(&f, f1, "wb") == 0) { fwrite(wav, 1, sizeof wav, f); fclose(f); }
        if (fopen_s(&f, f2, "wb") == 0) { fwrite(id3, 1, sizeof id3, f); fclose(f); }
        write_file(f3, "text");
    }
    SetEnvironmentVariableA("SB_MUSIC_LIB", lib);
    g_mus_selftest = 1;
    music_shot_fixture(0);
    if (ml_selftest(msg, sizeof msg) != 0) {
        _snprintf_s(why, sizeof why, _TRUNCATE, "%s", msg);
    }
    if (!why[0] && (gui_page_from_name("music") != P_MUSIC || strcmp(gui_page_key(P_MUSIC), "music") != 0)) {
        strcpy_s(why, sizeof why, "Seitenname music");
    }
    if (!why[0]) { /* Leiste: Music nach Audio & extras in beiden Spielen */
        int g;
        for (g = 0; g < 2 && !why[0]; g++) {
            loctab_set_game(g ? LGAME_LOC : LGAME_SB);
            if (nav_next(P_AUDIO, 1) != P_MUSIC || nav_next(P_MUSIC, -1) != P_AUDIO ||
                nav_next(P_MUSIC, 1) != P_PHOTOS) { /* W610: Tools nur LoC; W666: SB Extras; W929: Photos nach Music */
                _snprintf_s(why, sizeof why, _TRUNCATE, "%s: Reihenfolge um Music", g ? "LoC" : "SB");
            }
        }
    }
    if (!why[0]) {
        const char *v[3];
        uictl_t *ut;
        g_mus_loaded = 0;
        g_mus_st = -1;
        loctab_set_game(LGAME_SB);
        show_page(P_MUSIC);
        pump();
        ut = ui_find(ID_MUS_TAPE);
        if (g_page != P_MUSIC || !IsWindowVisible(ctl(ID_NAV0 + P_MUSIC)) || !ui_visible_on(ui_find(ID_MUS_ON), P_MUSIC) ||
            !ui_visible_on(ut, P_MUSIC) || ui_visible_on(ui_find(ID_MUS_ON), P_AUDIO) || g_mus.n != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "SB: Seite %d, Elemente/leer (n=%d)", g_page, g_mus.n);
        }
        v[0] = f1;
        v[1] = f2;
        v[2] = f3;
        if (!why[0] && music_add_paths_u8(v, 3) != 2) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Hinzufuegen: %d Soundtracks, %d Lieder", g_mus.n,
                        g_mus.n ? g_mus.st[0].n : -1);
        }
        if (!why[0] && (SendMessageW(ctl(ID_MUS_TRLIST), LB_GETCOUNT, 0, 0) != 2 || g_mus_fmt[0] != ML_FMT_WAV ||
                        g_mus_fmt[1] != ML_FMT_MP3)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Liste/Format (%d, %d)", g_mus_fmt[0], g_mus_fmt[1]);
        }
        if (!why[0]) { /* Ordner: beide Dateien sind schon drin (doppelt), c.txt bleibt draussen */
            v[0] = base;
            if (music_add_paths_u8(v, 1) != 0 || g_mus.st[0].n != 2) {
                strcpy_s(why, sizeof why, "Ordner fuegt doppelt/Fremdes hinzu");
            }
        }
        if (!why[0]) {
            SendMessageW(ctl(ID_MUS_TRLIST), LB_SETCURSEL, 1, 0);
            on_command(ID_MUS_TRUP, BN_CLICKED);
            on_command(ID_MUS_STNEW, BN_CLICKED); /* W629: New legt an und oeffnet sofort das Namensfeld */
            if (!g_mus_ren || !IsWindowVisible(ctl(ID_MUS_NAME)) || IsWindowVisible(ctl(ID_MUS_STNEW)) ||
                !IsWindowVisible(ctl(ID_MUS_RENOK)) || IsWindowVisible(ctl(ID_MUS_TAPE))) {
                strcpy_s(why, sizeof why, "W629 New: Namensfeld/Save nicht offen bzw. Knopfzeile sichtbar");
            }
            ui_settext(ctl(ID_MUS_NAME), "Tape B");
            on_command(ID_MUS_RENOK, BN_CLICKED);
            if (!why[0] && (g_mus_ren || IsWindowVisible(ctl(ID_MUS_NAME)) || !IsWindowVisible(ctl(ID_MUS_STNEW))))
                strcpy_s(why, sizeof why, "W629 Save: Namensfeld bleibt offen");
            on_command(ID_MUS_TAPE, BN_CLICKED);
            ml_init(&chk);
            if (ml_load(&chk, lib) != 0 || chk.n != 2 || chk.st[0].n != 2 || strcmp(chk.st[1].name, "Tape B") != 0 ||
                chk.sb_tape != 2 || _stricmp(chk.st[0].t[0], f2) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "Datei: n=%d tape=%d", chk.n, chk.sb_tape);
            }
            ml_free(&chk);
        }
        if (!why[0]) { /* W629: Umbenennen per Knopf, Enter (music_key), Esc = abbrechen, leerer Name abgelehnt,
                        * Doppelklick und F2 oeffnen das Feld, Wechsel des Soundtracks bricht ab */
            char st[200], kl[8];
            strcpy_s(kl, sizeof kl, sb_lang_code());
            on_command(ID_MUS_STREN, BN_CLICKED);
            ui_gettext(ctl(ID_MUS_NAME), st, sizeof st);
            if (!g_mus_ren || strcmp(st, g_mus.st[g_mus_st].name) != 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "W629 Rename: Feld '%s'", st);
            ui_settext(ctl(ID_MUS_NAME), "Night Drive");
            if (!why[0] && (!music_key(ctl(ID_MUS_NAME), VK_RETURN) || g_mus_ren ||
                            strcmp(g_mus.st[g_mus_st].name, "Night Drive") != 0))
                strcpy_s(why, sizeof why, "W629 Enter: nicht umbenannt");
            if (!why[0]) {
                music_key(ctl(ID_MUS_STLIST), VK_F2);
                ui_settext(ctl(ID_MUS_NAME), "Verworfen");
                if (!g_mus_ren || !music_key(ctl(ID_MUS_NAME), VK_ESCAPE) || g_mus_ren ||
                    strcmp(g_mus.st[g_mus_st].name, "Night Drive") != 0)
                    strcpy_s(why, sizeof why, "W629 F2/Esc: Abbrechen aenderte den Namen");
            }
            if (!why[0]) {
                on_command(ID_MUS_STLIST, LBN_DBLCLK);
                ui_settext(ctl(ID_MUS_NAME), "   ");
                on_command(ID_MUS_RENOK, BN_CLICKED);
                if (!g_mus_ren || strcmp(g_mus.st[g_mus_st].name, "Night Drive") != 0)
                    strcpy_s(why, sizeof why, "W629 Doppelklick/leerer Name: nicht abgelehnt");
                SendMessageW(ctl(ID_MUS_STLIST), LB_SETCURSEL, 0, 0);
                on_command(ID_MUS_STLIST, LBN_SELCHANGE);
                if (!why[0] && (g_mus_ren || g_mus_st != 0))
                    strcpy_s(why, sizeof why, "W629 Wechsel bricht Umbenennen nicht ab");
            }
            for (st[0] = 0; !why[0] && st[0] < 2; st[0]++) { /* Texte EN/DE */
                sb_lang_set(st[0] ? "de" : "en");
                if (!strstr(LT("gui.mus_ren_how"), "Enter") || !strstr(LT("gui.mus_ren_how"), "Esc") ||
                    strcmp(LT("gui.mus_stdel"), LT("gui.mus_del")) == 0)
                    _snprintf_s(why, sizeof why, _TRUNCATE, "W629 Texte %s", st[0] ? "de" : "en");
            }
            sb_lang_set(kl);
        }
        if (!why[0]) { /* LoC: kein Band-Knopf, gleiche Bibliothek */
            loctab_set_game(LGAME_LOC);
            show_page(P_MUSIC);
            pump();
            if (g_page != P_MUSIC || ui_visible_on(ui_find(ID_MUS_TAPE), P_MUSIC) || g_mus.n != 2) {
                strcpy_s(why, sizeof why, "LoC: Band-Knopf sichtbar oder andere Bibliothek");
            }
        }
    }
    if (!why[0]) { /* Schalter <-> Einstellungen, Standard aus */
        lcfg_defaults(&s);
        if (s.boombox_own || s.boombox_radio) {
            strcpy_s(why, sizeof why, "Standard nicht aus");
        }
        music_from_settings(&s);
        on_command(ID_MUS_ON, BN_CLICKED);
        music_to_settings(&s);
        if (!why[0] && (!s.boombox_own || s.boombox_radio)) {
            strcpy_s(why, sizeof why, "Schalter -> boombox_own");
        }
        on_command(ID_MUS_ON, BN_CLICKED);
        music_to_settings(&s);
        if (!why[0] && s.boombox_own) {
            strcpy_s(why, sizeof why, "Schalter aus");
        }
    }
    if (!why[0]) { /* Texte EN/DE vorhanden, Experimental genannt, keine Musik mitgeliefert */
        if (!strstr(LT("gui.mus_on"), "Experimental") || !strstr(LT("gui.mus_hint"), "MP3") ||
            strstr(LT("gui.mus_hint"), "http")) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "Text '%.80s'", LT("gui.mus_on"));
        }
    }
    g_mus_loaded = 0;
    g_mus_st = -1;
    ml_free(&g_mus);
    g_mus_selftest = 0;
    SetEnvironmentVariableA("SB_MUSIC_LIB", keep_env_ok ? keep_env : NULL);
    loctab_set_game(keep_game);
    show_page(keep_page);
    DeleteFileA(lib);
    {
        char d[1200];
        _snprintf_s(d, sizeof d, _TRUNCATE, "%s\\music", base);
        RemoveDirectoryA(d);
    }
    DeleteFileA(f1);
    DeleteFileA(f2);
    DeleteFileA(f3);
    RemoveDirectoryA(base);
    if (!why[0]) {
        GT_OK("74n W601 BOOMBOX-OWN (Seite Music in SB und LoC nach Audio & extras, Bibliothek anlegen/ordnen/Band, "
              "Formate am Kopf, Fremddateien/Doppelte draussen, Schalter boombox_own Standard aus, Texte)");
    } else {
        GT_FAIL("74n W601 BOOMBOX-OWN", "%s", why);
    }
}
