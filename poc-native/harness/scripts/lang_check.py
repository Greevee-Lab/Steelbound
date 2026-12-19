# -*- coding: utf-8 -*-
"""W142 L10N-EN: Konsistenzpruefung der Sprachdateien.

Prueft:
  1. Jeder im Code benutzte Schluessel existiert in en.lang.
  2. de.lang ist vollstaendig (gleiche Menge wie en.lang).
  3. Keine verwaisten Schluessel (in en.lang, aber unbenutzt).
  4. Platzhalter (%d, %s, ...) stimmen je Schluessel zwischen en und de ueberein.
  5. Format: key=Wert (kein Leer um den Schluessel, Wert darf mit Leer
     beginnen; [a-z0-9_.], keine Duplikate, kein Leer am Wertende).

Aufruf: python lang_check.py [poc-native]
Exit 0 = gruen. Laeuft auch im Build (CMake-Target lang_check).
"""
import os
import re
import sys

PREFIXES = ("gui.", "ovl.", "bind.", "fx.", "vr.", "app.", "cfg.", "msg.", "as.")

SRC = [
    "launcher/src/launcher_gui.c",
    "launcher/src/launcher_gui_int.h",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_draw.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_settings.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_help.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_bind.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_gearz.c",  # W546 (#124) GEAR-ZONES
    "launcher/src/launcher_gui_insig.c",  # W554 INSIGNIA-EDITOR (gui.ins_*)
    "launcher/src/launcher_gui_test_insig.c",  # W554: Selbsttest Abzeichen-Editor
    "launcher/src/launcher_gui_assist.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_content.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_loc.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_hub.c",  # W470 LAUNCHER-HUB
    "launcher/src/launcher_gui_camp.c",  # W827 KAMP-K40: Kampagnen-Tab (gui.cw_*)
    "launcher/src/launcher_gui_campme.c",  # W839 KAMP-K40b: My pilot/Transfer mit eigenen Daten (gui.cpl_*, gui.cxf_*)
    "launcher/src/launcher_gui_test_w839.c",  # W839: Selbsttest (Meldungstexte)
    "launcher/src/launcher_gui_camptrade.c",  # W850 KAMP-HANDEL: Trade (gui.ctr_*)
    "launcher/src/launcher_gui_test_w850.c",  # W850: Selbsttest (Meldungstexte)
    "launcher/src/launcher_gui_iface.c",  # W573 LAUNCHER-TIDY (Interface, Tools)
    "launcher/src/launcher_gui_wpreset.c",  # W873 LOADOUT-DEFAULTS (gui.wpl_*)
    "launcher/src/launcher_gui_wpshare.c",  # W892 SHARE: Karte VT configuration (gui.wpx_*)
    "launcher/src/launcher_gui_wpsel.c",  # W892 Nachtrag 2: Auswahl + Pack-Ersteller (gui.wps_*, gui.wpp_*)
    "launcher/src/launcher_wpjson.c",  # W892: Fehlertexte des .sbloadout.json-Lesers (gui.wpx_err_*)
    "launcher/src/launcher_gui_rcam.c",  # W882 REPLAY-KAMERA (gui.rcam_*)
    "launcher/src/launcher_gui_monq.c",  # W683: Monitor image (Wahl per Kachel/Optionsfeld, Statuszeile)
    "launcher/src/launcher_gui_music.c",  # W601 BOOMBOX-OWN (Seite Music, gui.mus_*)
    "launcher/src/launcher_gui_music_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_gui_music.c
    "launcher/src/launcher_gui_msg.c",  # W632 LAUNCHER-DIALOG (gui.dlg_*)
    "launcher/src/launcher_gui_gbanana.c",  # W650 PACK-MGR (gui.gb_*, gui.gbh_*); W894: gui.mod_tab_*
    "launcher/src/launcher_gui_gbanana_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_gui_gbanana.c
    "launcher/src/launcher_gui_modlib.c",  # W894 MODS: Library (gui.ml_*, gui.mod_mgr, gui.pk_mods_bar)
    "launcher/src/launcher_gui_modlib_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_gui_modlib.c
    "launcher/src/launcher_gui_hangar.c",  # W897 HANGAR: Fenster (gui.hg_*)
    "launcher/src/launcher_gui_hangar_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_gui_hangar.c
    "launcher/src/launcher_gui_hangar_insig.inc",  # W928 HANGAR-INSIGNIA: Seite Insignia + Packs (gui.ins_*, ipk_/ipx_/ipi_)
    "launcher/src/launcher_gui_hangar_insig_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_gui_hangar_insig.inc
    "launcher/src/launcher_insig_pack.c",  # W928 Teil 2: Pack-Fehler/-Gruende (gui.ipk_*)
    "launcher/src/launcher_insig_pack_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_insig_pack.c
    "launcher/src/launcher_questions.c",  # W896 QUESTIONS: Fragenregister (gui.q_*, gui.netq_*)
    "launcher/src/launcher_colors.c",  # W897: Fehlertexte .sbcolors.json (gui.hg_err_*)
    "launcher/src/launcher_gui_test_w897.c",  # W897: Selbsttest (Meldungstexte)
    "launcher/src/launcher_gui_mods.c",  # W894 Nachtrag 2: Werkzeugleiste/Zeilen (gui.seg_*, gui.gb_likes/views)
    "launcher/src/launcher_gui_netrep.c",  # W496 NET-TELEMETRY
    "launcher/src/launcher_gui_netrep_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_gui_netrep.c
    "launcher/src/launcher_gui_perfrep.c",  # W768 PERF-REPORT
    "launcher/src/launcher_gui_slowpc.c",  # W859 SLOW-PC (#259): Warnung nach dem Spiel (gui.spc_*)
    "launcher/src/launcher_gui_slowpc_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_gui_slowpc.c
    "launcher/src/launcher_xmas.c",  # W792 LAUNCHER-XMAS (gui.xmas_greet)
    "launcher/src/launcher_xmas_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_xmas.c
    "launcher/src/launcher_gui_lxsetup.c",  # W755 LINUX-SETUP (gui.lxs_*)
    "launcher/src/launcher_gui_account.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_test_loc.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_gui_test.c",  # W462 LAUNCHER-SPLIT
    "launcher/src/launcher_ctrl.c",
    "launcher/src/launcher_cfg.c",
    "launcher/src/launcher_assist.c",
    "launcher/src/launcher.c",
    "launcher/src/launcher_cli_selftest.c",  # W939 V7: CLI-Selbsttest (aus launcher.c)
    "launcher/src/launcher_saves.c",  # W199 SAVE-IMPORT
    "launcher/src/launcher_saves_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_saves.c
    "launcher/src/launcher_rules.c",  # W171 LAUNCHER-P2P3 (gui.rule_*)
    "launcher/src/launcher_rules_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_rules.c
    "launcher/src/launcher_alpha.c",  # W272 ALPHA-TEST (gui.alpha_*)
    "launcher/src/launcher_alpha_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_alpha.c
    "launcher/src/launcher_alpha.inc",  # W272: Seite Alpha Test
    "launcher/src/launcher_alpha_gui_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_alpha.inc
    "launcher/src/launcher_games.c",  # W276 LOC-LAUNCH (gui.loc_*)
    "launcher/src/launcher_games_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_games.c
    "launcher/src/launcher_diag.inc",  # W279 DIAG-CRASH (gui.dg_*)
    "launcher/src/launcher_diag_gui_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_diag.inc
    "harness/src/sb_overlay.c",
    "harness/src/sb_ovl_loclock.h",  # W416 LOC-ESC-MENU (ovl.ll_*)
    "harness/src/sb_nethud.c",  # W374 LOC-NET-OVERLAY (ovl.nh_*)
    "harness/src/render_fx_rem.c",
    "harness/src/vr.c",
    "creator/src/creator.c",  # W155 PACK-CREATOR
    "creator/src/creator_gui.c",
    "harness/src/emu_main.c",  # W150: Startfehler (Abbild/Version)
    "harness/src/sb_rauto.c",  # W254 REPLAY-LAUNCHER (Hinweis beim Replay-Start)
    "harness/src/sb_mauto.c",  # W272 ALPHA-TEST (Hinweis beim Teststart)
    "harness/src/sb_quick.c",  # W590 SB-QUICKSTART (Hinweis bei Fehlschlag)
    "harness/src/sb_origflag.h",  # W278 ORIG-FLAG (Gruppennamen, ovl.of_g_*)
    "harness/src/sb_origview.c",  # W278 (Einblendung, ovl.of_*)
    "launcher/src/launcher_orig.c",  # W278 (Hinweis, gui.of_*)
    "launcher/src/launcher_orig_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_orig.c
    "launcher/src/launcher_loctp.c",  # W336 LOC-TESTPARTNER (gui.loctp_*, nur intern)
    "launcher/src/launcher_loctp_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_loctp.c
    "launcher/src/launcher_loctp_gui.inc",  # W336: Dialog/Knoepfe (nur intern)
    "launcher/src/launcher_loctp_gui_test.inc",  # W939 V9: Selbsttest/Testzugriffe aus launcher_loctp_gui.inc
    "harness/src/loc_rulenet.c",  # W420 LOC-CLIPDUMP: Match-Regel/Version (loc.rule_*, loc.ver_*)
    "harness/src/loc_bot.c",  # W731 BOT-COMMS: Rueckmeldung der Bots auf COMM-Befehle (loc.botcomm.*)
    "harness/src/loc_botnotify_rule.h",  # W802 BOT-NOTIFY: Textschluessel je Meldung (loc.botcomm.*)
    "harness/src/krnl_file.c",  # W434 LOC-PILOT-LOST: Spielstand-Ordner (loc.save_*)
    "harness/src/loc_chatnet.c",  # W437 LOC-CHAT: Systemzeilen und Eingabeaufforderung (chat.*)
    "harness/src/loc_netpanel.c",  # W447 LOC-NET-AUTO: Netz-Panel der Lobby (ovl.np_*)
    "harness/src/loc_netwarn.c",  # W726 NET-INDICATOR: Netz-Hinweis im Spiel (ovl.nw_*)
    "harness/src/loc_slowpc.c",  # W859 SLOW-PC (#259): Banner im Spiel (ovl.spc_*)
    "harness/src/loc_replayctl.c",  # W457 LOC-REPLAY-CTRL: Replay-Bedienhilfe (ovl.lrp_*)
    "harness/src/sb_rcam.c",  # W882 REPLAY-KAMERA: Bedienhilfe der freien Kamera (ovl.rcam_*)
    "harness/src/loc_lobbywidget.c",  # W460 LOC-LOBBY-WIDGET: offene Lobbys (ovl.lw_*)
    "harness/src/loc_menuwidget.c",  # W541 MENU-WIDGET: Hauptmenue-Uebersicht (ovl.mw_*)
    "harness/src/loc_net.c",  # W517 HOSTRESUME: Hinweis Fortsetzung der Treffpunkt-Verbindung (loc.relink_*)
    "harness/src/loc_hostmig.c",  # W520 HOSTMIG (loc.hostmig_*)
    "harness/src/loc_camp.c",  # W845 KAMP-K34: Kaufablehnung/Beute (loc.camp_*)
    "harness/src/loc_items.c",  # W924 KAMP-K22: Item-Drop-Meldung (loc.item_drop_*)
    "harness/src/loc_botroster.c",  # W668 BOT-NEXT: Werte des Bot-Overlays (ovl.bt_*)
    "harness/src/loc_botload.c",  # W705 BOT-VTPICK: Arten der Waffen-Presets (ovl.bt_ld_*)
    "harness/src/loc_botui.c",  # W668 BOT-NEXT: Status des Bot-Overlays (ovl.bt_st_*)
    "harness/src/loc_botui.h",  # W864 LOC-ONLINE-BOTS: Kopf des Bot-Panels je Sitzungsart (ovl.bt_tag*)
    "harness/src/loc_hostmig_prog.h",  # W523 HOSTMIG-SCOPE (hm_decide: Toast-Beschreibungen)
    "harness/src/ctrl_light_core.c",  # W789 CTRL-LIGHT-OVERLAY: Lampentabelle (ovl.cl_ev_*, ovl.cl_bt_*)
    "harness/src/ctrl_light.c",  # W789: Anzeige (ovl.cl_unbound)
]

# W180 EXPORT: Quellen, die im Community-Export (noch) fehlen duerfen (Pack
# Creator erst mit Phase 2, s. inventory.tsv). Fehlt eine, werden ihre
# Schluessel (Praefix) nicht als verwaist gemeldet; privat ist alles da.
OPTIONAL_SRC = {
    "creator/src/creator.c": "gui.crt_",
    "creator/src/creator_gui.c": "gui.crt_",
    # W336: Testpartner nur in der internen Ausgabe (community.include nimmt beide heraus)
    "launcher/src/launcher_loctp.c": "gui.loctp_",
    "launcher/src/launcher_loctp_gui.inc": "gui.loctp_",
    "launcher/src/launcher_loctp_test.inc": "gui.loctp_",
    "launcher/src/launcher_loctp_gui_test.inc": "gui.loctp_",
}
missing_prefixes = []

KEY_RE = re.compile(r"^[a-z0-9_]+(\.[a-z0-9_]+)+$")
# LT("k"), sb_lang("k"), sb_lang_w("k" + jedes Literal mit Sprach-Praefix
# (deckt Tabellen mit Schluesseln ab, z. B. kCtrlElems, Overlay-Labels).
USE_RE = re.compile(r'(?:\bLT|\bsb_lang(?:_w)?)\s*\(\s*"([^"]+)"')
LIT_RE = re.compile(r'"((?:gui|ovl|bind|fx|vr|app|cfg|msg|as|chat|loc)\.[A-Za-z0-9_.]+)"')  # W437: chat.*, W520: loc.* (loc_hostmig.c)
PH_RE = re.compile(r"%(?:\d+\$)?[+#\-0 ]*(?:\d+|\*)?(?:\.(?:\d+|\*))?"
                   r"(?:hh|h|ll|l|j|z|t|L|I64|I32|w)?[diuoxXfFeEgGaAcspS%]")

fails = []
warns = []


def fail(msg):
    fails.append(msg)


def parse_lang(path):
    """-> dict key: (value, line). Fehler -> fail()."""
    ents = {}
    with open(path, encoding="utf-8-sig") as f:
        for ln, line in enumerate(f, 1):
            t = line.rstrip("\r\n")
            s = t.strip()
            if not s or s.startswith("#"):
                continue
            if "=" not in t:
                fail(f"{path}:{ln}: Zeile ohne '=': {t[:60]!r}")
                continue
            left, _, val = t.partition("=")
            key = left.strip()
            if not key:
                fail(f"{path}:{ln}: leerer Schluessel")
                continue
            if not KEY_RE.match(key):
                fail(f"{path}:{ln}: Schluessel '{key}' verletzt [a-z0-9_.]")
                continue
            if left != key:
                fail(f"{path}:{ln}: Leer um den Schluessel '{key}' (Format: key=Wert)")
                continue
            if val != val.rstrip(" \t"):
                fail(f"{path}:{ln}: Wert endet mit Leerzeichen ('{key}')")
                continue
            # Wert darf mit Leer beginnen (Overlay-Einzug, angehaengte Saetze).
            if key in ents:
                fail(f"{path}:{ln}: doppelter Schluessel '{key}'")
                continue
            ents[key] = (val, ln)
    return ents


def strip_comments(src):
    out = []
    i, n = 0, len(src)
    instr = False
    while i < n:
        c = src[i]
        if instr:
            out.append(c)
            if c == "\\" and i + 1 < n:
                out.append(src[i + 1])
                i += 2
                continue
            if c == '"':
                instr = False
            i += 1
        else:
            if c == '"':
                instr = True
                out.append(c)
                i += 1
            elif c == "/" and i + 1 < n and src[i + 1] == "/":
                while i < n and src[i] != "\n":
                    i += 1
            elif c == "/" and i + 1 < n and src[i + 1] == "*":
                i += 2
                while i < n and not (src[i] == "*" and i + 1 < n and src[i + 1] == "/"):
                    out.append("\n" if src[i] == "\n" else " ")
                    i += 1
                i += 2
            else:
                out.append(c)
                i += 1
    return "".join(out)


def collect_used(root):
    used = {}  # key -> [ Fundstellen ]
    for rel in SRC:
        p = os.path.join(root, rel)
        if rel in OPTIONAL_SRC and not os.path.isfile(p):
            missing_prefixes.append(OPTIONAL_SRC[rel])
            warns.append(f"{rel} fehlt (Export ohne Pack Creator) - "
                         f"Schluessel {OPTIONAL_SRC[rel]}* nicht auf Verwaisung geprueft")
            continue
        with open(p, encoding="utf-8", errors="replace") as f:
            clean = strip_comments(f.read())
        lines = clean.split("\n")
        for ln, line in enumerate(lines, 1):
            if line.lstrip().startswith("#"):
                continue  # #include "vr.h" u. a.: kein Sprachschluessel
            for m in USE_RE.finditer(line):
                used.setdefault(m.group(1), []).append(f"{rel}:{ln}")
            for m in LIT_RE.finditer(line):
                used.setdefault(m.group(1), []).append(f"{rel}:{ln}")
    return used


def placeholders(val):
    ph = []
    for m in PH_RE.finditer(val):
        if m.group(0) == "%%":
            continue
        ph.append(m.group(0))
    return sorted(ph)


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..")
    root = os.path.abspath(root)
    en_p = os.path.join(root, "lang", "en.lang")
    de_p = os.path.join(root, "lang", "de.lang")
    if not os.path.isfile(en_p) or not os.path.isfile(de_p):
        print(f"lang_check: {en_p} oder {de_p} fehlt", file=sys.stderr)
        return 2
    en = parse_lang(en_p)
    de = parse_lang(de_p)
    used = collect_used(root)

    for key, at in sorted(used.items()):
        if key not in en:
            fail(f"Schluessel '{key}' benutzt ({at[0]}{', ...' if len(at) > 1 else ''}), fehlt in en.lang")
    for key in sorted(set(en) - set(de)):
        ln = en[key][1]
        fail(f"Schluessel '{key}' (en.lang:{ln}) fehlt in de.lang")
    for key in sorted(set(de) - set(en)):
        ln = de[key][1]
        fail(f"Schluessel '{key}' (de.lang:{ln}) fehlt in en.lang")
    for key in sorted(set(en) - set(used)):
        if missing_prefixes and key.startswith(tuple(missing_prefixes)):
            continue
        ln = en[key][1]
        fail(f"Schluessel '{key}' (en.lang:{ln}) ist verwaist (unbenutzt)")
    for key in sorted(set(en) & set(de)):
        pe, pd = placeholders(en[key][0]), placeholders(de[key][0])
        if pe != pd:
            fail(f"Schluessel '{key}': Platzhalter en={pe} de={pd}")
    # W460: der Lader (sb_lang.c, Harness und Launcher) nimmt hoechstens LANG_ENT_MAX Eintraege je Datei; alles
    # dahinter fiel still auf Englisch zurueck (de.lang 2243 > 2048).
    try:
        with open(os.path.join(root, "harness", "src", "sb_lang.c"), encoding="utf-8", errors="replace") as f:
            m = re.search(r"#define\s+LANG_ENT_MAX\s+(\d+)", f.read())
        cap = int(m.group(1)) if m else 0
    except OSError:
        cap = 0
    if cap and max(len(en), len(de)) > cap:
        fail(f"{max(len(en), len(de))} Eintraege > LANG_ENT_MAX {cap} (sb_lang.c) - Rest waere ohne Uebersetzung")
    # W827: ebenso die Dateigroesse (LANG_FILE_MAX): de.lang 200 KB > 192 KiB fiel ab dem Ende still auf Englisch
    # zurueck (Lader liest hoechstens LANG_FILE_MAX - 1 Bytes).
    try:
        with open(os.path.join(root, "harness", "src", "sb_lang.c"), encoding="utf-8", errors="replace") as f:
            m = re.search(r"#define\s+LANG_FILE_MAX\s+\((\d+)\s*\*\s*1024\)", f.read())
        fcap = int(m.group(1)) * 1024 if m else 0
    except OSError:
        fcap = 0
    for lp in (en_p, de_p):
        sz = os.path.getsize(lp)
        if fcap and sz >= fcap:
            fail(f"{os.path.basename(lp)} {sz} Bytes >= LANG_FILE_MAX {fcap} (sb_lang.c) - Rest waere ohne Uebersetzung")
    if not fcap:
        fail("LANG_FILE_MAX in sb_lang.c nicht gefunden")
    # Harte Faelle: Key-Literal ohne LT() ausserhalb bekannter Tabellen?
    # (Hinweis, kein Fehler: Tabellen halten Schluessel ohne LT.)
    for w in warns:
        print(f"Warnung: {w}")
    for e in fails:
        print(f"FEHLER: {e}")
    n = len(en)
    print(f"lang_check: {n} Schluessel, {len(used)} benutzt, "
          f"{len(fails)} Fehler")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
