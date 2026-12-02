/* launcher_gui_test_w633.c - W633 ESC-SIMPLE: GUI-Selbsttest (Fall 74q). Laeuft im offenen Test-Fenster (ausserhalb
 * des Bildschirms, ohne Fokus), nur Fixtures im TEMP-Ordner (keine Spieldaten, keine Eingaben, nie die echte user.cfg).
 * Prueft den Weg ESC-Menue -> Launcher: Eine Datei, wie sie das schlanke ESC-Menue beim Verlassen schreibt
 * (sb_overlay.c ov_save/sb_ovl_cfg_write: Zeilen ersetzen, fehlende Schluessel unter ihrer Section anhaengen), mit
 * Ton aus, Kopfhoerer an, Lautstaerken 55/100/70/100, Maus-Empfindlichkeit 9, Profil default_full und dem versteckten
 * Schalter esc_advanced=1. Der Launcher uebernimmt die Werte wie nach dem Spielende (W259 disk_refresh:
 * lcfg_merge_external gegen den Basis-Stand), zeigt sie auf der Karte "Sound & volume" bzw. bei Steuerung (lesbarer
 * Profilname), und sein eigenes Speichern behaelt esc_advanced=1 (unverwalteter Schluessel). */
#include "launcher_gui_int.h"



static void w633_check(char *why, size_t cap)
{
    launcher_settings_t base, ui, disk, back;
    char f[1300], tmp[1024], d[200], want[200], id[64], buf[60000];
    FILE *fp;
    size_t got;
    int n;
    u8_GetTempPath(tmp, sizeof tmp);
    _snprintf_s(f, sizeof f, _TRUNCATE, "%sw633_user_%lu.cfg", tmp, GetCurrentProcessId());
    u8_DeleteFile(f);
    /* Startstand: Launcher-Standard (Ton an, Lautsprecher, 100 %) wie zuletzt gespeichert */
    lcfg_defaults(&base);
    strcpy_s(base.input_profile, sizeof base.input_profile, "keyboard_default");
    base.mouse_sens = 6;
    if (lcfg_save_user(f, &base) != 0) {
        strcpy_s(why, cap, "W633: Ausgangsdatei nicht schreibbar");
        return;
    }
    /* ESC-Menue schreibt (gleiches Verfahren wie sb_ovl_cfg_write): bekannte Zeilen ersetzen, dazu esc_advanced */
    {
        static const char *const kv[][2] = { { "audio", "0" }, { "audio_hrtf", "1" }, { "volume_master", "55" },
                                             { "volume_sfx", "70" }, { "mouse_sens", "9" },
                                             { "input_profile", "default_full" } };
        char out[60000], line[2048];
        size_t ol = 0;
        int done[6] = { 0 }, k;
        buf[0] = 0;
        if (u8_fopen_s(&fp, f, "rb") != 0 || !fp) {
            strcpy_s(why, cap, "W633: Ausgangsdatei nicht lesbar");
            return;
        }
        out[0] = 0;
        while (fgets(line, sizeof line, fp)) {
            char *nl = line + strcspn(line, "\r\n"), *p = line;
            int rep = 0;
            *nl = 0;
            p += strspn(p, " \t");
            for (k = 0; k < 6 && !rep; k++) {
                size_t kl = strlen(kv[k][0]);
                if (!done[k] && strncmp(p, kv[k][0], kl) == 0 && p[kl + strspn(p + kl, " \t")] == '=') {
                    ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "%s=%s\n", kv[k][0], kv[k][1]);
                    done[k] = rep = 1;
                }
            }
            if (!rep) {
                ol += (size_t)_snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "%s\n", line);
            }
        }
        fclose(fp);
        for (k = 0; k < 6; k++) {
            if (!done[k]) {
                _snprintf_s(why, cap, _TRUNCATE, "W633: Launcher-Datei ohne Zeile %s", kv[k][0]);
                u8_DeleteFile(f);
                return;
            }
        }
        _snprintf_s(out + ol, sizeof out - ol, _TRUNCATE, "[overlay]\nesc_advanced=1\n");
        write_file(f, out);
    }
    /* Launcher liest nach dem Spielende: Oberflaeche unveraendert = Basis -> alle Aenderungen der Datei uebernehmen */
    ui = base;
    disk = base;
    if (lcfg_load_file(f, &disk) != 0) {
        strcpy_s(why, cap, "W633: lcfg_load_file");
        u8_DeleteFile(f);
        return;
    }
    n = lcfg_merge_external(&ui, &base, &disk);
    if (n < 6 || ui.audio != 0 || ui.audio_hrtf != 1 || ui.volume_master != 55 || ui.volume_music != 100 ||
        ui.volume_sfx != 70 || ui.volume_voice != 100 || ui.mouse_sens != 9 || strcmp(ui.input_profile, "default_full") != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W633: uebernommen %d (Ton %d, Kopfh. %d, %d/%d/%d/%d, Maus %d, Profil %s)", n, ui.audio,
                    ui.audio_hrtf, ui.volume_master, ui.volume_music, ui.volume_sfx, ui.volume_voice, ui.mouse_sens,
                    ui.input_profile);
        u8_DeleteFile(f);
        return;
    }
    ui_from_settings(&ui);
    ui_gettext(ctl(ID_CTRL_PROF), d, sizeof d);
    ctrl_profile_from_ui(id, sizeof id);
    ctrl_prof_disp("default_full", want, sizeof want);
    if (ui_checked(ID_AUDIO) || !ui_checked(ID_HRTF) || ComboBox_GetCurSel(ctl(kVolId[0])) != 9 ||
        ComboBox_GetCurSel(ctl(kVolId[1])) != 0 || ComboBox_GetCurSel(ctl(kVolId[2])) != 6 ||
        ComboBox_GetCurSel(ctl(kVolId[3])) != 0 || ComboBox_GetCurSel(ctl(ID_MOUSE_SENS)) != 8) {
        _snprintf_s(why, cap, _TRUNCATE, "W633: Oberflaeche (Ton %d, Kopfh. %d, Regler %d/%d/%d/%d, Maus %d)", ui_checked(ID_AUDIO),
                    ui_checked(ID_HRTF), ComboBox_GetCurSel(ctl(kVolId[0])), ComboBox_GetCurSel(ctl(kVolId[1])),
                    ComboBox_GetCurSel(ctl(kVolId[2])), ComboBox_GetCurSel(ctl(kVolId[3])), ComboBox_GetCurSel(ctl(ID_MOUSE_SENS)));
    } else if (strcmp(id, "default_full") != 0 || strcmp(d, want) != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W633: Profil '%s' (ID '%s', erwartet '%s')", d, id, want);
    }
    /* Rundweg Oberflaeche -> Datei: Werte bleiben, esc_advanced=1 bleibt stehen */
    if (!why[0]) {
        lcfg_defaults(&back);
        ui_to_settings(&back);
        if (back.audio != 0 || back.audio_hrtf != 1 || back.volume_master != 55 || back.volume_sfx != 70 ||
            back.mouse_sens != 9 || strcmp(back.input_profile, "default_full") != 0) {
            strcpy_s(why, cap, "W633: Rundweg Oberflaeche");
        } else if (lcfg_save_user(f, &back) != 0) {
            strcpy_s(why, cap, "W633: lcfg_save_user");
        } else {
            buf[0] = 0;
            if (u8_fopen_s(&fp, f, "rb") == 0 && fp) {
                got = fread(buf, 1, sizeof buf - 1, fp);
                buf[got] = 0;
                fclose(fp);
            }
            if (!strstr(buf, "esc_advanced=1") || !strstr(buf, "volume_master=55") || !strstr(buf, "audio_hrtf=1") ||
                !strstr(buf, "input_profile=default_full")) {
                strcpy_s(why, cap, "W633: Launcher-Speichern verliert esc_advanced bzw. ESC-Werte");
            }
        }
    }
    u8_DeleteFile(f);
}

__declspec(noinline) void w633_gui_selftest(int *pass, int *fail)
{
    char why[400] = "";
    launcher_settings_t keep;
    lcfg_defaults(&keep);
    ui_to_settings(&keep);
    w633_check(why, sizeof why);
    ui_from_settings(&keep);
    if (!why[0]) {
        GT_OK("74q W633 ESC-SIMPLE (Datei wie das ESC-Menue: Ton aus, Kopfhoerer, Lautstaerken, Maus, Profil -> "
              "Launcher uebernimmt sie wie nach dem Spielende, zeigt sie (lesbarer Profilname) und behaelt esc_advanced=1)");
    } else {
        GT_FAIL("74q W633 ESC-SIMPLE", "%s", why);
    }
}
