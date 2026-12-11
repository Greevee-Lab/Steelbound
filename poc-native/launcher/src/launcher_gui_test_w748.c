/* launcher_gui_test_w748.c - W748 LINUX-SBC: GUI-Selbsttest (Fall 75h). Laeuft im offenen Test-Fenster (ausserhalb des
 * Bildschirms, ohne Fokus), nur Fixtures (keine Spieldaten, keine Eingaben, nie die echte Zwischenablage, nie ein
 * echter Controller). Wine wird mit g_lx_sim_wine vorgetaeuscht. Prueft:
 *  1 Startbefehle: sh-Quoting (Leerzeichen, ', $, ", Backslash; Steuerzeichen abgelehnt, zu kleiner Puffer), Steam-
 *    Startoption / Lutris-Pre-Launch / Pruefung / udev-Regel mit echtem Pfad, Platzhalter bei fehlendem/relativem Pfad
 *  2 Statustexte (rein): Windows unveraendert (Zadig/WinUSB), Bridge-Modus: verbunden / ohne Controller / keine Bridge /
 *    xpad-Hinweis, nie "Zadig"; EN und DE
 *  3 Windows: Knopf "Setup guide" wie bisher; Wine: Knopf "Linux setup" (passt in 156 px), R25 ohne Zadig
 *  4 Texte passen (EN/DE): Statuszeile (2 Zeilen), R25 (Regelfeld), Erstabfrage unter Wine
 *  5 echter Weg unter Wine-Simulation: STEELBOUND_SBC_BRIDGE auf einen geschlossenen Loopback-Port -> "No SBC bridge
 *    found" (update_sbc_status), Knopf -> Linux-Anleitung (HTML mit Befehlen, README-Link, kein Zadig) + Steam-
 *    Startoption als Zwischenablage-Text; ohne mitgelieferte Bridge Platzhalter + Hinweis */
#include "launcher_gui_int.h"
#include "launcher_start.h" /* lst_under_wine */

static int w748_btn_fits(int id, int *need, int *avail)
{
    const uictl_t *u = ui_find(id);
    wchar_t t[128];
    RECT q;
    SIZE sz = { 0, 0 };
    HDC dc;
    int n;
    if (!u || !u->h || (dc = GetDC(u->h)) == NULL) {
        return 0;
    }
    n = GetWindowTextW(u->h, t, 128);
    GetClientRect(u->h, &q);
    SelectObject(dc, g_f[F_SEMI]); /* breiteste Form */
    GetTextExtentPoint32W(dc, t, n, &sz);
    ReleaseDC(u->h, dc);
    *need = sz.cx;
    *avail = q.right - SX(16);
    return sz.cx <= *avail;
}

static void w748_cmds(char *why, size_t cap)
{
    char q[256], c[2600];
    static const char *const kP = "/home/pilot/Steel Bound/it's $HOME \"x\" a\\b/linux/sbc-bridge.py";
    if (lctrl_sh_quote("/a b/c", q, sizeof q) != 0 || strcmp(q, "'/a b/c'") != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W748 1 quote einfach '%s'", q);
    } else if (lctrl_sh_quote("it's", q, sizeof q) != 0 || strcmp(q, "'it'\\''s'") != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W748 1 quote Hochkomma '%s'", q);
    } else if (lctrl_sh_quote("a\nb", q, sizeof q) != -1 || q[0] || lctrl_sh_quote("a\tb", q, sizeof q) != -1 ||
               lctrl_sh_quote("abc", q, 5) != -1 || lctrl_sh_quote("", q, sizeof q) != 0 || strcmp(q, "''") != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W748 1 quote Steuerzeichen/Puffer/leer");
    } else if (lctrl_linux_cmd(LCTRL_LX_STEAM, kP, c, sizeof c) != 1 ||
               strcmp(c, "python3 '/home/pilot/Steel Bound/it'\\''s $HOME \"x\" a\\b/linux/sbc-bridge.py' --idle-exit "
                         "& %command%") != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W748 1 Steam '%.200s'", c);
    } else if (lctrl_linux_cmd(LCTRL_LX_LUTRIS, "/opt/sb/linux/sbc-bridge.py", c, sizeof c) != 1 ||
               strcmp(c, "/usr/bin/python3 '/opt/sb/linux/sbc-bridge.py' --idle-exit") != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W748 1 Lutris '%.200s'", c);
    } else if (lctrl_linux_cmd(LCTRL_LX_MONITOR, "/opt/sb/linux/sbc-bridge.py", c, sizeof c) != 1 ||
               strcmp(c, "python3 '/opt/sb/linux/sbc-bridge.py' --monitor") != 0) {
        _snprintf_s(why, cap, _TRUNCATE, "W748 1 Pruefung '%.200s'", c);
    } else if (lctrl_linux_cmd(LCTRL_LX_UDEV, "/opt/sb/linux/sbc-bridge.py", c, sizeof c) != 1 ||
               strncmp(c, "sudo cp '/opt/sb/linux/60-steel-battalion-controller.rules' /etc/udev/rules.d/\n",
                       sizeof "sudo cp '/opt/sb/linux/60-steel-battalion-controller.rules' /etc/udev/rules.d/\n" - 1) != 0 ||
               !strstr(c, "udevadm trigger")) {
        _snprintf_s(why, cap, _TRUNCATE, "W748 1 udev '%.200s'", c);
    } else if (lctrl_linux_cmd(LCTRL_LX_STEAM, NULL, c, sizeof c) != 0 || !strstr(c, "'" LCTRL_LX_PLACEHOLDER "'") ||
               lctrl_linux_cmd(LCTRL_LX_STEAM, "relative/sbc-bridge.py", c, sizeof c) != 0 ||
               lctrl_linux_cmd(LCTRL_LX_STEAM, "/x\n/sbc-bridge.py", c, sizeof c) != 0 || strchr(c, '\n') ||
               lctrl_linux_cmd(99, "/x", c, sizeof c) != -1) {
        _snprintf_s(why, cap, _TRUNCATE, "W748 1 Platzhalter/Fehler '%.200s'", c);
    }
}

static void w748_texts(char *why, size_t cap)
{
    char t[600];
    int li;
    for (li = 0; li < 2 && !why[0]; li++) {
        sb_lang_set(li ? "de" : "en");
        /* Windows (Bridge aus): unveraendert */
        if (lctrl_sbc_status_text(SBC_OK, SBC_BRIDGE_OFF, SBC_BST_IDLE, 0, t, sizeof t) != 0 ||
            strcmp(t, LT("gui.sbc_ok")) != 0 ||
            lctrl_sbc_status_text(SBC_ERR_DRIVER, SBC_BRIDGE_OFF, SBC_BST_IDLE, 1, t, sizeof t) == 0 ||
            strcmp(t, LT("gui.sbc_driver")) != 0 ||
            lctrl_sbc_status_text(SBC_ERR_NODEVICE, SBC_BRIDGE_OFF, SBC_BST_IDLE, 1, t, sizeof t) == 0 ||
            strcmp(t, LT("gui.sbc_none")) != 0) {
            _snprintf_s(why, cap, _TRUNCATE, "W748 2 %s Windows-Text veraendert '%.120s'", li ? "de" : "en", t);
            break;
        }
        /* Bridge (Wine) */
        if (lctrl_sbc_status_text(SBC_OK, SBC_BRIDGE_AUTO, SBC_BST_CONNECTED, 0, t, sizeof t) != 0 ||
            strcmp(t, LT("gui.sbc_br_ok")) != 0 ||
            lctrl_sbc_status_text(SBC_ERR_NODEVICE, SBC_BRIDGE_AUTO, SBC_BST_NO_CTRL, 1, t, sizeof t) == 0 ||
            strcmp(t, LT("gui.sbc_br_noctrl")) != 0 ||
            lctrl_sbc_status_text(SBC_ERR_DRIVER, SBC_BRIDGE_AUTO, SBC_BST_NO_ANSWER, 0, t, sizeof t) == 0 ||
            strcmp(t, LT("gui.sbc_br_none")) != 0 ||
            lctrl_sbc_status_text(SBC_ERR_NODEVICE, SBC_BRIDGE_FORCED, SBC_BST_NO_ANSWER, 1, t, sizeof t) == 0 ||
            strcmp(t, LT("gui.sbc_br_xpad")) != 0) {
            _snprintf_s(why, cap, _TRUNCATE, "W748 2 %s Bridge-Text '%.120s'", li ? "de" : "en", t);
            break;
        }
        {
            static const char *const kK[] = { "gui.sbc_br_ok", "gui.sbc_br_noctrl", "gui.sbc_br_none", "gui.sbc_br_xpad",
                                              "gui.rule_r25_linux", "gui.sbcq_text_linux", "gui.sbcq_later_linux",
                                              "gui.lx_btn" };
            int k;
            for (k = 0; k < (int)(sizeof kK / sizeof kK[0]) && !why[0]; k++) {
                const char *v = LT(kK[k]);
                if (!v[0] || strcmp(v, kK[k]) == 0 || strstr(v, "Zadig") || strstr(v, "WinUSB")) {
                    _snprintf_s(why, cap, _TRUNCATE, "W748 2 %s %s: leer/fehlt/Zadig", li ? "de" : "en", kK[k]);
                }
            }
        }
        if (!why[0] && !strstr(LT("gui.sbc_br_xpad"), li ? "Gamepad" : "seen as a gamepad")) {
            _snprintf_s(why, cap, _TRUNCATE, "W748 2 %s xpad-Hinweis", li ? "de" : "en");
        }
    }
}

/* 4: Texte passen in ihre Felder (Statuszeile, R25, Erstabfrage) */
static void w748_fit(char *why, size_t cap)
{
    static const char *const kSt[] = { "gui.sbc_br_ok", "gui.sbc_br_noctrl", "gui.sbc_br_none", "gui.sbc_br_xpad" };
    int li, k;
    for (li = 0; li < 2 && !why[0]; li++) {
        sb_lang_set(li ? "de" : "en");
        for (k = 0; k < 4 && !why[0]; k++) {
            if (!ui_text_fits(F_SMALL, LT(kSt[k]), CX0 + 18, CY0 + 80, COLW - 36, 34, 0)) {
                _snprintf_s(why, cap, _TRUNCATE, "W748 4 %s %s passt nicht in die Statuszeile", li ? "de" : "en", kSt[k]);
            }
        }
        if (!why[0] && !ui_text_fits(F_TINY, LT("gui.rule_r25_linux"), CX0 + 18, CY0 + 116, COLW - 36, 30, 0)) {
            _snprintf_s(why, cap, _TRUNCATE, "W748 4 %s R25 passt nicht", li ? "de" : "en");
        }
        /* Erstabfrage: label(F_SMALL, ..., NRQ_X + 22, SBCQ_Y + 50, NRQ_W - 44, SBCQ_H - 120) mit NRQ_X = CX0 + 8,
         * NRQ_W = CW - 16, SBCQ_Y = CY0 + 96, SBCQ_H = 222 (launcher_gui_netrep.c) */
        if (!why[0] && !ui_text_fits(F_SMALL, LT("gui.sbcq_text_linux"), CX0 + 30, CY0 + 146, CW - 60, 102, 0)) {
            _snprintf_s(why, cap, _TRUNCATE, "W748 4 %s Erstabfrage-Text passt nicht", li ? "de" : "en");
        }
    }
}

__declspec(noinline) void w748_gui_selftest(int *pass, int *fail)
{
    char why[400] = "", keep_lang[8], t[600], keep_env[96];
    static char html[65536];
    int keep_page = g_page, keep_sim = g_lx_sim_wine, need = 0, avail = 0, li;
    DWORD ne = GetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", keep_env, sizeof keep_env);
    lr_env_t env;
    lr_res_t rr[LR_N];
    launcher_settings_t s;
    strcpy_s(keep_lang, sizeof keep_lang, sb_lang_code());

    w748_cmds(why, sizeof why);
    if (!why[0]) {
        w748_texts(why, sizeof why);
    }

    /* 3: Knopf + R25 - Windows wie bisher, unter Wine Linux */
    for (li = 0; li < 2 && !why[0]; li++) {
        sb_lang_set(li ? "de" : "en");
        g_lx_sim_wine = 0;
        ui_apply_language();
        show_page(P_CTRL);
        pump();
        ui_gettext(ctl(ID_CTRL_ZADIG), t, sizeof t);
        if (lst_under_wine()) {
            /* echter Wine-Lauf (Linux-Bank): Knopf ist schon "Linux setup" */
        } else if (strcmp(t, LT("gui.zadig_btn")) != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W748 3 %s Windows-Knopf '%s'", li ? "de" : "en", t);
            break;
        }
        g_lx_sim_wine = 1;
        ui_apply_language();
        pump();
        ui_gettext(ctl(ID_CTRL_ZADIG), t, sizeof t);
        if (strcmp(t, LT("gui.lx_btn")) != 0 || !IsWindowVisible(ctl(ID_CTRL_ZADIG))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W748 3 %s Wine-Knopf '%s'", li ? "de" : "en", t);
        } else if (!w748_btn_fits(ID_CTRL_ZADIG, &need, &avail)) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W748 3 %s Knopf zu schmal (%d > %d px)", li ? "de" : "en", need,
                        avail);
        }
        if (!why[0]) {
            memset(&env, 0, sizeof env);
            memset(&s, 0, sizeof s);
            env.s = &s;
            env.sbc_found = 0;
            s.sbc_usb = 1;
            env.sbc_linux = 1;
            lrules_eval(&env, rr);
            if (!rr[25].active || strcmp(rr[25].text, LT("gui.rule_r25_linux")) != 0) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W748 3 %s R25 Wine '%.100s'", li ? "de" : "en", rr[25].text);
            }
            env.sbc_linux = 0;
            lrules_eval(&env, rr);
            if (!why[0] && (!rr[25].active || strcmp(rr[25].text, LT("gui.rule_r25")) != 0)) {
                _snprintf_s(why, sizeof why, _TRUNCATE, "W748 3 %s R25 Windows '%.100s'", li ? "de" : "en", rr[25].text);
            }
        }
    }
    if (!why[0]) {
        w748_fit(why, sizeof why);
    }

    /* 5: echter Weg unter Wine-Simulation */
    if (!why[0]) {
        sb_lang_set("en");
        g_lx_sim_wine = 1;
        SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", "127.0.0.1:1"); /* nichts hoert dort: keine Bridge */
        update_sbc_status();
        if (g_sbc_rc == 0 || strcmp(g_sbc_txt, LT("gui.sbc_br_none")) != 0 ||
            sbc_bridge_state() != SBC_BST_NO_ANSWER) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W748 5 Status ohne Bridge rc=%d '%.100s' state=%d", g_sbc_rc,
                        g_sbc_txt, sbc_bridge_state());
        }
    }
    if (!why[0]) {
        g_lx_test_unix = "/home/pilot/Games/Steelbound/linux/sbc-bridge.py";
        g_lx_clip[0] = '\0';
        zadig_open(); /* unter Wine -> Linux-Anleitung, Test: nur schreiben */
        if (strcmp(g_lx_clip, "python3 '/home/pilot/Games/Steelbound/linux/sbc-bridge.py' --idle-exit & %command%") != 0) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W748 5 Zwischenablage '%.150s'", g_lx_clip);
        }
        linux_setup_build(html, sizeof html, g_lx_test_unix);
        if (!why[0] && (!strstr(html, "python3 &#39;/home/pilot/Games/Steelbound/linux/sbc-bridge.py&#39; --idle-exit "
                                      "&amp; %command%") &&
                        !strstr(html, "python3 '/home/pilot/Games/Steelbound/linux/sbc-bridge.py' --idle-exit &amp; "
                                      "%command%"))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W748 5 HTML ohne Steam-Zeile");
        }
        if (!why[0] && (!strstr(html, LX_README_URL) || !strstr(html, "/usr/bin/python3") ||
                        !strstr(html, "60-steel-battalion-controller.rules") || strstr(html, "Zadig") ||
                        strstr(html, "zadig.akeo") || strstr(html, "<script") ||
                        strstr(html, LCTRL_LX_PLACEHOLDER))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W748 5 HTML-Inhalt (README/Lutris/udev/kein Zadig/kein Platzhalter)");
        }
        g_lx_test_unix = "";
        linux_setup_build(html, sizeof html, NULL);
        if (!why[0] && (!strstr(html, LCTRL_LX_PLACEHOLDER) || !strstr(html, "linux folder"))) {
            _snprintf_s(why, sizeof why, _TRUNCATE, "W748 5 HTML ohne Bridge: Platzhalter/Hinweis fehlt");
        }
        g_lx_test_unix = NULL;
    }

    SetEnvironmentVariableA("STEELBOUND_SBC_BRIDGE", ne && ne < sizeof keep_env ? keep_env : NULL);
    g_lx_sim_wine = keep_sim;
    g_lx_test_unix = NULL;
    sb_lang_set(keep_lang);
    ui_apply_language();
    update_sbc_status();
    show_page(keep_page);
    if (!why[0]) {
        GT_OK("75h W748 LINUX-SBC (Startbefehle sicher gequotet, Bridge-Statustexte, Knopf Linux setup nur unter Wine, "
              "Texte passen EN/DE, Anleitung + Steam-Startoption, Windows unveraendert)");
    } else {
        GT_FAIL("75h W748 LINUX-SBC", "%s", why);
    }
}
