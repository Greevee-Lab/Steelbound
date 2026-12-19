#include "launcher_saves.h"
/* launcher.c - Startanwendung (A10, W26/W47/W78/W82): CLI und
 * Start des Clients (Selbsttest seit W939 V7 in launcher_cli_selftest.c).
 * Die Oberflaeche steht seit W82 in launcher_gui.c
 * (W-API, randlos, Hintergrundbild). CLI: --selftest, --check,
 * --write-user-cfg, --start [--dry-run] [--vr], --profile NAME, --list-profiles,
 * --set k=v;... [--client-dir D], --ui-shot, --bind-shot, --gui-start-dry.
 * Quelltext ASCII; Zeichenketten intern UTF-8 (launcher_u8.h), Nutzertexte
 * deutsch mit echten Umlauten. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "launcher_cfg.h"
#include "launcher_ctrl.h"
#include "launcher_wpjson.h" /* W892 --loadout-check */
#include "launcher_u8.h"
#include "launcher_app.h"
#include "launcher_rules.h" /* W171 */
#include "sb_lang.h" /* W142 L10N */
#include "launcher_assist.h" /* W143 Assistent-cfg */
#include "sb_edition.h" /* W116 EDITIONS */
#include "sb_userdata.h" /* W150 USER-DATA */
#include "sb_gamever.h" /* W231 US-LAUNCHER */
#include "sb_pack.h" /* W582: --pack-check */
#include "launcher_update.h" /* W250 UPDATE-CHECK */
#include "launcher_gbanana.h" /* W650 PACK-MGR */
#include "launcher_campwar.h" /* W827 KAMP-K40 */
#include "launcher_camppilot.h" /* W839 KAMP-K40b */
#include "launcher_camptrade.h" /* W850 KAMP-HANDEL */
#include "launcher_alpha.h" /* W272 ALPHA-TEST: Teststart Mission + VT */
#include "launcher_games.h" /* W276 LOC-LAUNCH */
#include "launcher_diag.h" /* W279 DIAG-CRASH */
#include "launcher_start.h" /* W713 PROTON-DIAG */
#include "sb_compat.h"     /* W857: --shader-check */
#include "launcher_orig.h" /* W278 ORIG-FLAG */
#include "launcher_layout.h" /* W281 LAUNCHER-SIZE */
#include "launcher_account.h"
#include "launcher_acchelp.h" /* W537 */ /* W328 STEELNET-ACCOUNT */
#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
#include "launcher_loctp.h" /* W336 LOC-TESTPARTNER (nur interne Ausgabe) */
#endif

static void dpi_init(void)
{
    /* Per-Monitor-DPI, ohne Manifest: erst V2-Kontext versuchen, dann
     * systemweit. Alles Best-Effort (alte Windows: 96 dpi). */
    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (u32) {
        typedef BOOL(WINAPI * CtxFn)(DPI_AWARENESS_CONTEXT);
        typedef UINT(WINAPI * DpiFn)(HWND);
        CtxFn set_ctx = (CtxFn)GetProcAddress(
            u32, "SetProcessDpiAwarenessContext");
        if (set_ctx) {
            set_ctx((DPI_AWARENESS_CONTEXT)-4); /* PER_MONITOR_AWARE_V2 */
        } else {
            typedef BOOL(WINAPI * AwareFn)(void);
            AwareFn aware =
                (AwareFn)GetProcAddress(u32, "SetProcessDPIAware");
            if (aware) {
                aware();
            }
        }
        (void)sizeof(DpiFn);
    }
}


/* ---------------- CLI (Tests/Automatisierung) ---------------- */

static HANDLE g_out;
static int g_out_console;

static void cli_console(void)
{
    /* GUI-Subsystem: Eltern-Konsole anzapfen, damit --selftest etc. in
     * PowerShell sichtbar sind (Doppelklick: kein Handle, egal). Ein
     * geerbtes Handle (Pipe/Datei) hat Vorrang. */
    DWORD mode;
    g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!g_out || g_out == INVALID_HANDLE_VALUE) {
        AttachConsole(ATTACH_PARENT_PROCESS);
        g_out = GetStdHandle(STD_OUTPUT_HANDLE);
    }
    if (g_out == INVALID_HANDLE_VALUE) {
        g_out = NULL;
    }
    g_out_console = g_out && GetConsoleMode(g_out, &mode);
}

/* W82: Ausgabe UTF-8. Konsole -> WriteConsoleW (Umlaute richtig),
 * Pipe/Datei -> UTF-8-Bytes mit CRLF (wie bisher im Textmodus). */
int cli_printf(const char *fmt, ...)
{
    static char buf[16384];
    static char crlf[32768];
    va_list ap;
    int n;
    DWORD wr;
    va_start(ap, fmt);
    n = _vsnprintf_s(buf, sizeof buf, _TRUNCATE, fmt, ap);
    va_end(ap);
    if (n < 0) {
        n = (int)strlen(buf);
    }
    if (!g_out) {
        return n;
    }
    if (g_out_console) {
        static wchar_t w[16384];
        int wn = u8_to_w(buf, w, 16384);
        WriteConsoleW(g_out, w, (DWORD)wn, &wr, NULL);
    } else {
        int i, o = 0;
        for (i = 0; buf[i] && o < (int)sizeof crlf - 2; i++) {
            if (buf[i] == '\n' && (i == 0 || buf[i - 1] != '\r')) {
                crlf[o++] = '\r';
            }
            crlf[o++] = buf[i];
        }
        WriteFile(g_out, crlf, (DWORD)o, &wr, NULL);
    }
    return n;
}

#define printf cli_printf

/* W532 AVFP: reine Test- und Entwicklerwerkzeuge (Selbsttest, Konto-Kommandozeile, Import-Fuzzer) nur in
 * Entwickler-Builds bzw. im nicht ausgelieferten Test-Launcher (SB_LAUNCHER_SELFTEST, s. CMakeLists.txt). */
#if (defined(SB_TEST_HOOKS) && SB_TEST_HOOKS) || SB_LAUNCHER_SELFTEST
#define LCLI_DEV_TOOLS 1
#else
#define LCLI_DEV_TOOLS 0
#endif

static void cli_usage(void)
{
#if !LCLI_DEV_TOOLS
    /* W543 AV-MOTW: Der ausgelieferte Launcher hat nur noch eine kurze Hilfe (die lange Entwickler-Hilfe mit allen
     * Test- und Bildschalter-Optionen war ~4 KB Kommandozeilentext in der Exe). Alle Optionen funktionieren weiter. */
    printf("Steelbound - launcher. Without arguments: window.\n"
           "  --lang en|de        user interface language\n"
           "  --client-dir DIR    client folder\n"
           "  --check             show effective settings\n"
           "  --userdata          show data folders\n"
           "  --diag-package      create a diagnostic package (nothing is uploaded)\n"
           "More: docs/GETTING_STARTED.md and docs/FAQ.md\n");
#else
    printf("Steelbound.exe - Launcher (A10, Welle 3; bis W639 sb_launcher.exe)\n"
           "  --no-intro              Fenster ohne Startanimation, Vorspann und Startsound (W639, W648)\n"
#if defined(SB_TEST_HOOKS) && SB_TEST_HOOKS
           "  --intro-wav DATEI       W648: Startsound als WAV schreiben (Kontrolle, nichts wird abgespielt)\n"
#endif
           "Ohne Argumente: Fenster. Mit Argumenten (Exit 0 = ok):\n"
#if LCLI_DEV_TOOLS
           "  --selftest              alle CLI-Tests (Exit 0 = gr" U8_UE "n)\n"
           "  --steelnet AKTION ...   W328 Pilotenkonto (create|check|status|login|...; Test: SB_STEELNET_API/PIN, SB_ACCOUNT_DIR)\n"
#endif
           "  --check                 effektive Einstellungen + Validierung\n"
           "  --check-image PFAD      Spiel-Abbild pruefen (Version, lesbar)\n"
           "  --pack-check PFAD [--game sb|loc]  Texturpaket pruefen (Exit 0 gruen, 1 gelb, 2 rot)\n"
           "  --userdata              Datenorte (Modus, Pfade) + Selbsttest\n"
           "  --write-user-cfg        user.cfg schreiben (startet nicht)\n"
           "  --start                 user.cfg schreiben + Client starten\n"
           "  --dry-run               mit --start: nur schreiben, nicht starten\n"
           "  --vr                    mit --start: VR-Start (sonst Bildschirm)\n"
           "  --game sb|loc           mit --start: Spiel (loc = Line of Contact: noch\n"
           "                          gesperrt, Meldung + Exit 3, W276)\n"
           "  --wait                  mit --start: auf Client warten, Exitcode deuten\n"
           "  --replay ID             mit --start: gespeichertes Replay direkt abspielen (experimentell)\n"
           "  --replay-camera N       mit --replay: Kamera fest (0 Cockpit, 1 Vollbild, 2..6 au" U8_SZ "en)\n"
           "  --alpha-mission N       mit --start/--gui-start-dry: Teststart Mission N (0 Training, 1..23)\n"
           "  --alpha-vt V            dazu VT-Modell (1..22, -1 = Vorgabe der Mission)\n"
           "  --alpha-diff D          dazu Schwierigkeit (-1 Spielvorgabe, 0 Rookie..5 Armageddon)\n"
           "  --alpha-skip-intro      dazu Intro/Startsequenz " U8_UE "berspringen (wo m" U8_OE "glich)\n"
           "  --profile NAME          Profil statt user.cfg als Basis laden\n"
           "  --save-profile NAME     Profil aus Basis + --set speichern\n"
           "  --list-profiles         Profile + Standard-Profil auflisten\n"
           "  --set \"k=v;k=v\"         Einstellungen " U8_AE "ndern\n"
           "  --client-dir DIR        Client-Ordner (statt Suche)\n"
           "  --shot N|alle           Test: Seite N (0..6) als BMP sichern\n"
           "  --shot-out DIR          Ziel f" U8_UE "r --shot (Default: %%TEMP%%)\n"
           "  --write-user-profile R    Benutzerprofil user_R.ini schreiben\n"
           "  --controls-export OUT     W419: Steuerung (aktives Profil + Werte) als .sbcontrols\n"
           "  --controls-check DATEI    W419: .sbcontrols nur pruefen (nichts aendern)\n"
           "  --loadout-check DATEI     W892: .sbloadout.json nur pruefen (nichts aendern)\n"
#if LCLI_DEV_TOOLS
           "  --controls-fuzz N [--seed S]  W430: Mutations-Fuzzer fuer den Import (Standard 200000)\n"
#endif
           "                            (Basis --from B, --set-bind \"e=a;...\", --force)\n"
           "  --bind-shot[=AKTION]    Test: Belegungs-Dialog sichern (BMP+PNG)\n"
           "  --bind-learn            mit --bind-shot: Lernmodus im Bild (W228)\n"
           "  --joy-shot              Test: Joystick/HOTAS-Dialog sichern (PNG, Beispieldaten)\n"
           "  --insig-shot[=import|import_logo|export|pack|nomark|help] Test: Hangar-Seite Insignia (LoC), PNG mit Beispielen\n"
           "  --ui-shot SEITE|alle    Test: Seiten als PNG (play, display, graphics, packs,\n"
           "                          interface, controls, audio, advanced,\n"
           "                          multiplayer + tools = LoC, testtools (W573;\n"
           "                          alias alpha); alte Namen start, grafik,\n"
           "                          remaster, ton, steuerung, profile, pfade gelten\n"
           "                          weiter); Fenster immer au" U8_SZ "erhalb des\n"
           "                          Bildschirms, ohne Fokus\n"
           "  --state NAME            mit --ui-shot: Regelzustand (nodata, fullscreen,\n"
           "                          window43, controller, custom, diag, pack2, pack3,\n"
           "                          effectpack, ready, ready_controller,\n"
           "                          update_ask, update_new, update_dev, crash,\n"
           "                          loc_empty, loc_ok, loc_sb, loc_start = Bereich\n"
           "                          Line of Contact, W276, loc_exp = loc_ok mit\n"
           "                          Hinweisband, W293, loc_wide = loc_ok mit\n"
           "                          Bildformat 16:9, W326, loc_169 = LoC-Standard\n"
           "                          16:9 + Fade out, W414, advanced = Anzeige/Grafik\n"
           "                          mit Feinreglern, W291, fade = Breitbild\n"
           "                          Fade out mit Verlaufszeile, W296, fpslist/\n"
           "                          fpslist_auto = Bildratenliste offen, W309,\n"
           "                          loc_acc_none|unsec|ok|view|signin = Pilotenkonto, W328,\n"
           "                          loc_acc_view_unsec|view_login|view_ok = Account-Seite, W399,\n"
           "                          loc_acc_view_manage|view_net|signin_code|view_unsec_login =\n"
           "                          Kontoseite mit Aufklappern bzw. Server nicht erreichbar, W418,\n"
           "                          loc_acc_view_unsec_nogt|view_gt_edit|view_gt_taken|view_gtoff|\n"
           "                          view_off|view_code|view_login_err|signin_login = Kontoseite W502,\n"
           "                          ready_hover/loc_hover = Maus auf dem inaktiven Spielnamen, W398),\n"
           "                          nur Anzeige (Packs-Ordner: Umgebung SB_PACKS_DIR)\n"
           "  --dpi N                 mit --ui-shot/--bind-shot: DPI erzwingen\n"
           "  --sim-monitors LISTE    W309: simulierte Monitore fuer --ui-shot/Tests,\n"
           "                          z. B. 165 oder 60/144,165 (erster = Startmonitor,\n"
           "                          /N = Hoechstrate; W745: 60@1024x768 = mit Aufloesung)\n"
           "  --ui-font classic       W745: Schrift ohne Segoe UI Variable (wie Windows 10/\n"
           "                          Server, z. B. CI-Runner) fuer --ui-shot/Tests\n"
           "  --sim-work WxH          W745: Arbeitsflaeche fuer den Erststart (Fenster/randlos)\n"
           "                          nachstellen, z. B. 1024x728 (CI-Runner)\n"
           "  --sim-date JJJJ-MM-TT   W792: Datum fuer den Weihnachts-Skin (10.-24.12.) nachstellen\n"
           "                          (Fenster, --ui-shot; sonst nutzen Shots nie das echte Datum)\n"
           "  --layout 0|a|b          W281 Entwurf: Layout (0 = heute, a = groesser,\n"
           "                          b = mehr Platz); sonst launcher_ui.cfg launcher_layout,\n"
           "                          Standard a/normal\n"
           "  --ui-size compact|normal|large  W281: UI-Groesse (a/b)\n"
           "  --work WxH              W281: Arbeitsflaeche in Pixeln (Einpassen testen)\n"
           "                          (144 = 150 %%)\n"
           "  --bg 0|1|beide          mit --ui-shot: Hintergrundbild\n"
           "  --lang en|de            Sprache (statt [ui] lang aus cfg)\n"
           "  --update-check          Test: einmal auf neue Version pr" U8_UE "fen (W250,\n"
           "                          --as-version V statt der eingebauten Version)\n"
           "  --diag-package          Diagnosepaket (ZIP im Datenordner, bereinigt, W279)\n"
           "  --gui-start-dry         Test: GUI-Startpfad (user.cfg +\n"
           "                          Spielerbetrieb), Client nicht starten\n");
#endif /* LCLI_DEV_TOOLS */
}

static const char *cli_value(int argc, char **argv, const char *flag)
{
    int i;
    size_t n = strlen(flag);
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], flag) == 0 && i + 1 < argc) {
            return argv[i + 1];
        }
        if (strncmp(argv[i], flag, n) == 0 && argv[i][n] == '=') {
            return argv[i] + n + 1;
        }
    }
    return NULL;
}

/* W272: --alpha-* lesen (fehlt -> Standard, keine Zahl -> -9999 = ungueltig).
 * 1 = --alpha-mission angegeben (Teststart). */
static int cli_alpha(int argc, char **argv, la_sel_t *a)
{
    static const char *const k[3] = { "--alpha-mission", "--alpha-vt", "--alpha-diff" };
    int *dst[3], i, j, on = 0;
    dst[0] = &a->mission;
    dst[1] = &a->vt;
    dst[2] = &a->diff;
    a->mission = 0;
    a->vt = -1;
    a->diff = -1;
    a->skip_intro = 0;
    for (i = 0; i < 3; i++) {
        for (j = 1; j < argc; j++) {
            if (strcmp(argv[j], k[i]) == 0) {
                const char *v = j + 1 < argc ? argv[j + 1] : "";
                char *e = NULL;
                long n = strtol(v, &e, 10);
                *dst[i] = (v[0] && e && !*e && n > -1000 && n < 1000) ? (int)n : -9999;
                on |= i == 0;
            }
        }
    }
    for (j = 1; j < argc; j++) {
        if (strcmp(argv[j], "--alpha-skip-intro") == 0) {
            a->skip_intro = 1;
        }
    }
    return on;
}

static int cli_flag(int argc, char **argv, const char *flag)
{
    int i;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], flag) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Effektive Einstellungen: Defaults -> sb_native.cfg -> user.cfg (optional)
 * -> Standard-Profil (optional, gewinnt). user_info beschreibt die
 * user.cfg-Lage fuer die Statuszeile (darf NULL sein). */
void app_load_effective(const char *client_dir, launcher_settings_t *s,
                        char *user_info, size_t user_cap, int *kind_out,
                        const char *lang_override)
{
    char p[1200];
    int keys = 0, kind = 0;
    lcfg_defaults(s);
    _snprintf_s(p, sizeof p, _TRUNCATE, "%s/sb_native.cfg", client_dir);
    lcfg_load_file(p, s);
    {
        /* W87: sb_native.cfg ist testorientiert (mouse_mode=relative =
         * bitgenau alt). Spieler-Standard des Launchers bleibt absolut,
         * bis user.cfg oder ein Profil etwas anderes sagt. */
        launcher_settings_t d;
        lcfg_defaults(&d);
        s->mouse_mode = d.mouse_mode;
        /* W170 LAUNCHER-P1/B12: ebenso rt_scale (Testlaeufe fahren 1,
         * Spieler-Standard ist auto; user.cfg/Profil gewinnen danach). */
        s->rt_scale = d.rt_scale;
        s->rt_scale_dyn = d.rt_scale_dyn;
        /* W424: Testkette faehrt sb_allied_squads=0 (bitgleich), Spieler-Standard ist 1 */
        s->sb_allied_squads = d.sb_allied_squads;
    }
    lcfg_user_cfg_path(client_dir, p, sizeof p); /* W150 USER-DATA */
    s->gfx_preset_rev = 0; /* W296 PRESET-ORIG: Stand kommt aus user.cfg (fehlt = vor W296) */
    if (lcfg_load_file_count(p, s, &keys) == 0) {
        kind = 1;
        /* W250: eine user.cfg, die nur die Update-Antwort traegt (Frage beim
         * allerersten Start beantwortet, nie gespeichert), bleibt Erststart. */
        if (keys == 1 && lupd_cfg_get(p) >= 0) {
            kind = 0;
        }
    }
    lcfg_gfx_migrate_fps(s); /* W296: altes "Original - 120 FPS" -> Original (Monitor auto); jede andere Rate bleibt */
    {
        /* Standard-Profil gewinnt ueber user.cfg (W47). */
        char dflt[64], err[512];
        launcher_settings_t ps;
        if (lcfg_profile_get_default(client_dir, dflt, sizeof dflt) == 0 &&
            lcfg_profile_load(client_dir, dflt, &ps, err, sizeof err) == 0) {
            *s = ps;
            kind = 2;
        }
    }
    /* W142: Sprache steht erst nach allen Ladungen fest (Hinweis danach). */
    if (lang_override && *lang_override) {
        strcpy_s(s->lang, sizeof s->lang,
                 _stricmp(lang_override, "de") == 0 ? "de" : "en");
    }
    sb_lang_set(s->lang);
    if (user_info) {
        if (kind == 2) {
            char dflt[64];
            if (lcfg_profile_get_default(client_dir, dflt, sizeof dflt) != 0) {
                dflt[0] = '\0';
            }
            _snprintf_s(user_info, user_cap, _TRUNCATE,
                        LT("app.profile_loaded"), dflt);
        } else if (kind == 1) {
            _snprintf_s(user_info, user_cap, _TRUNCATE,
                        LT("app.usercfg_loaded"), keys);
        } else {
            strncpy_s(user_info, user_cap, LT("app.no_usercfg"), _TRUNCATE);
        }
    }
    if (kind_out) {
        *kind_out = kind;
    }
}

#define load_effective app_load_effective

/* W217 FIRST-RUN: siehe launcher_app.h. */
int app_firstrun_defaults(launcher_settings_t *s, unsigned langid, int work_w,
                          int work_h)
{
    int r = 0;
#if SB_EDITION_COMMUNITY
    if ((langid & 0x3FF) == 0x07 /* LANG_GERMAN */) {
        strcpy_s(s->lang, sizeof s->lang, "de");
        r |= 1;
    }
#else
    (void)langid; /* private Edition: Erstsprache bleibt Deutsch */
#endif
    /* Client-Fenster = width x height Innenflaeche + Rahmen/Titel
     * (WS_OVERLAPPEDWINDOW, ca. 16 x 39 px bei 100 %). Passt das nicht in
     * die Arbeitsflaeche (z. B. 2560 x 1080 auf 1920 x 1080), ragt das
     * Fenster aus dem Bild -> randlos (Monitoraufloesung, Hor+). */
    if (s->window_mode == 0 && work_w > 0 && work_h > 0 &&
        (s->width + 16 > (unsigned)work_w || s->height + 39 > (unsigned)work_h)) {
        s->window_mode = 1;
        r |= 2;
    }
    return r;
}

/* W217: Importtabelle eines PE-Abbilds (als Bild abgebildet) durchsuchen. */
static int pe_imports_mapped(const unsigned char *base, const char *dll)
{
    const IMAGE_DOS_HEADER *dh = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS32 *nh;
    const IMAGE_DATA_DIRECTORY *dd;
    const IMAGE_IMPORT_DESCRIPTOR *id;
    if (dh->e_magic != IMAGE_DOS_SIGNATURE) {
        return -1;
    }
    nh = (const IMAGE_NT_HEADERS32 *)(base + dh->e_lfanew);
    if (nh->Signature != IMAGE_NT_SIGNATURE ||
        nh->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) {
        return -1;
    }
    dd = &nh->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dd->VirtualAddress || !dd->Size) {
        return 0;
    }
    for (id = (const IMAGE_IMPORT_DESCRIPTOR *)(base + dd->VirtualAddress);
         id->Name; id++) {
        if (_stricmp((const char *)(base + id->Name), dll) == 0) {
            return 1;
        }
    }
    return 0;
}

int app_pe_imports(const wchar_t *file, HMODULE mod, const char *dll)
{
    int r;
    HMODULE h = mod;
    if (!h) {
        /* Als Bild-Ressource abbilden: keine Ausfuehrung, keine Abhaengig-
         * keiten laden (geht auch, wenn VCRUNTIME140.dll fehlt). */
        h = LoadLibraryExW(file, NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (!h) {
            return -1;
        }
    }
    /* Bei Ressourcen-Abbildung markieren die unteren Bits den Handle. */
    r = pe_imports_mapped((const unsigned char *)((ULONG_PTR)h & ~(ULONG_PTR)3), dll);
    if (!mod) {
        FreeLibrary(h);
    }
    return r;
}

int app_client_runtime_missing(const char *client_dir, const char *probe_name,
                               char *missing, size_t cap)
{
    static const char kVcrt[] = "VCRUNTIME140.dll";
    char emu[1200];
    wchar_t w[1200], wn[64];
    HMODULE h;
    if (missing && cap) {
        missing[0] = '\0';
    }
    _snprintf_s(emu, sizeof emu, _TRUNCATE, "%s/sb_emu.dll", client_dir);
    u8_to_w(emu, w, 1200);
    if (!probe_name && app_pe_imports(w, NULL, kVcrt) != 1) {
        return 0; /* sb_emu.dll fehlt/statisch gelinkt: nichts zu pruefen */
    }
    if (!probe_name) {
        probe_name = kVcrt;
    }
    u8_to_w(probe_name, wn, 64);
    /* Gleiche Suche wie beim Laden von sb_emu.dll: seit W332 SEC begrenzt
     * sb_ldr.exe den DLL-Suchpfad auf System32 (bzw. SysWOW64), der
     * Client-Ordner zaehlt nicht mehr (Schutz vor untergeschobenen DLLs).
     * Echtes Laden statt Datendatei: eine 64-Bit-Kopie zaehlt nicht. */
    h = LoadLibraryExW(wn, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (h) {
        FreeLibrary(h);
        return 0;
    }
    if (missing && cap) {
        strcpy_s(missing, cap, probe_name);
    }
    return 1;
}

/* --write-user-profile: Test-Hook + CLI-Weg zum Belegungs-Dialog.
 * Basis laden, --set-bind "elem=alt,alt;..." anwenden, als
 * profiles/user_<REST>.ini speichern. 0 = ok. */
static int cli_write_user_profile(const char *client_override, const char *rest,
                                  const char *base, const char *setbind,
                                  int force)
{
    char client[1024], fn[72], pname[68], dir[1100], path[1200], err[1024];
    lctrl_bind_t b;
    int has_ldr;
    lcfg_find_client_dir(client_override, client, sizeof client, &has_ldr);
    if (!has_ldr) {
        printf("FEHLER: kein sb_ldr.exe in '%s' (Client-Ordner?).\n", client);
        return 1;
    }
    if (!lctrl_user_rest_ok(rest)) {
        printf("FEHLER: Name ung" U8_UE "ltig (1-40: Buchstaben, Ziffern, _ - .).\n");
        return 1;
    }
    lctrl_user_filename(rest, fn, sizeof fn);
    strcpy_s(pname, sizeof pname, fn);
    pname[strlen(pname) - 4] = '\0'; /* ".ini" ab */
    if (lctrl_name_shipped(pname)) {
        printf("FEHLER: Standardprofile werden nie " U8_UE "berschrieben.\n");
        return 1;
    }
    lctrl_bind_init(&b);
    if (base && *base) {
        char bp[1200];
        if (lctrl_input_profile_path(client, base, bp, sizeof bp) != 0 ||
            lctrl_bind_load_file(bp, &b) != 0) {
            printf("FEHLER: Basis-Profil '%s' nicht lesbar.\n", base);
            return 1;
        }
    }
    if (setbind && *setbind) {
        static char work[4096];
        char *one, *ctx = NULL;
        strcpy_s(work, sizeof work, setbind);
        for (one = strtok_s(work, ";", &ctx); one;
             one = strtok_s(NULL, ";", &ctx)) {
            char *eq = strchr(one, '=');
            int idx;
            if (!eq) {
                printf("FEHLER: --set-bind braucht elem=wert ('%s').\n", one);
                return 1;
            }
            *eq = '\0';
            idx = lctrl_bind_elem_index(one);
            if (idx < 0) {
                printf("FEHLER: unbekanntes Element '%s'.\n", one);
                return 1;
            }
            lctrl_bind_set(&b, idx, eq + 1);
        }
    }
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%s/profiles", client);
    lcfg_mkdir_p(dir);
    _snprintf_s(path, sizeof path, _TRUNCATE, "%s/%s", dir, fn);
    if (!force && u8_GetFileAttributes(path) != INVALID_FILE_ATTRIBUTES) {
        printf("FEHLER: '%s' existiert (mit --force " U8_UE "berschreiben).\n",
               path);
        return 1;
    }
    if (lctrl_bind_save(path, &b, base ? base : "", err, sizeof err) != 0) {
        printf("FEHLER: %s\n", err);
        return 1;
    }
    printf("ok: %s gespeichert (Basis '%s').\n", path,
           base ? base : "(leer)");
    return 0;
}

/* W582 TEX-DUMP-REAL: --pack-check <datei|ordner> [--game sb|loc] - dieselbe Pruefung wie die Packs-Seite
 * (sb_pack_check_fit, harness/src/sb_packscan.c) fuer externe Werkzeuge (Texture Studio). --game prueft V2 gegen eine
 * bekannte Fassung des Spiels (SB: Europe, LoC: Media-Patch), ohne --game keine Spielpruefung. Ausgabe erste Zeile
 * "<green|yellow|red> <pfad>", dann reason/detail. Exit 0 = gruen, 1 = gelb, 2 = rot, 64 = Aufruf falsch. Nur Lesen. */
static int cli_pack_check(const char *path_u8, const char *game)
{
    static const char *const kV[3] = { "red", "yellow", "green" };
    char acp[1100], reason[64] = "", detail[400] = "", made[32] = "";
    const char *xbe = NULL;
    int st, fit = 0;
    if (!path_u8 || !path_u8[0]) {
        printf("usage: Steelbound --pack-check <pack.sbpack|folder> [--game sb|loc]\n");
        return 64;
    }
    if (game && game[0]) {
        if (_stricmp(game, "sb") == 0) {
            xbe = sb_gamever_family_sha(0);
        } else if (_stricmp(game, "loc") == 0) {
            xbe = SB_GAMEVER_LOC_SHA;
        } else {
            printf("usage: --game sb|loc\n");
            return 64;
        }
    }
    u8_to_acp(path_u8, acp, sizeof acp);
    st = sb_pack_check_fit(acp, xbe, reason, sizeof reason, detail, sizeof detail, &fit, made, sizeof made);
    if (st < 0 || st > 2) {
        st = 0;
    }
    printf("%s %s\n", kV[st], path_u8);
    if (reason[0]) {
        printf("reason: %s %s\n", reason, detail);
    }
    printf("game: %s\n", !xbe ? "not checked" : fit == SB_PACK_FIT_NO ? "does not fit"
                                                 : fit == SB_PACK_FIT_FAMILY ? "fits (family)"
                                                 : fit == SB_PACK_FIT_EXACT ? "fits (exact version)"
                                                 : fit == SB_PACK_FIT_OTHER ? "fits (other known version)" : "unknown");
    return st == 2 ? 0 : st == 1 ? 1 : 2;
}

static int cli_check(const char *client_override, const char *profile)
{
    launcher_settings_t s;
    char client[1024], err[1024], dflt[64];
    int has_ldr, n;
    char names[32][64];
    lcfg_find_client_dir(client_override, client, sizeof client, &has_ldr);
    if (profile) {
        if (lcfg_profile_load(client, profile, &s, err, sizeof err) != 0) {
            printf("FEHLER: %s\n", err);
            return 1;
        }
        printf("profil: %s\n", profile);
    } else {
        char ui[128];
        load_effective(client, &s, ui, sizeof ui, NULL, NULL);
        printf("user.cfg: %s\n", ui);
    }
    printf("client: %s (sb_ldr.exe %s)\n", client,
           has_ldr ? "gefunden" : "FEHLT");
    printf("xbe_path=%s\nmedia_root=%s\nhdd_root=%s\n", s.xbe_path,
           s.media_root, s.hdd_root);
    printf("width=%u height=%u present_interval=%d fps_limit=%d audio=%d "
           "audio_live=%d aspect_mode=%d\n",
           s.width, s.height, s.present_interval, s.fps_limit, s.audio,
           s.audio_live, s.aspect_mode);
    printf("input_profile=%s sbc_usb=%d interp_fps=%d\n",
           s.input_profile[0] ? s.input_profile : LCFG_PROFILE_DEFAULT,
           s.sbc_usb, s.interp_fps);
    n = lcfg_profile_list(client, names, 32);
    if (lcfg_profile_get_default(client, dflt, sizeof dflt) != 0) {
        strcpy_s(dflt, sizeof dflt, "(keines)");
    }
    printf("profile: %d, standard: %s\n", n, dflt);
    if (lcfg_validate(&s, err, sizeof err) != 0) {
        printf("FEHLER: %s\n", err);
        return 1;
    }
    printf("ok: Einstellungen g" U8_UE "ltig.\n");
    return 0;
}

static int cli_save_profile(const char *client_override, const char *name,
                            const char *base_profile, const char *set)
{
    launcher_settings_t s;
    char client[1024], err[1024];
    int has_ldr;
    lcfg_find_client_dir(client_override, client, sizeof client, &has_ldr);
    if (!has_ldr) {
        printf("FEHLER: kein sb_ldr.exe in '%s' (Client-Ordner?).\n", client);
        return 1;
    }
    if (base_profile) {
        if (lcfg_profile_load(client, base_profile, &s, err, sizeof err) !=
            0) {
            printf("FEHLER: %s\n", err);
            return 1;
        }
    } else {
        load_effective(client, &s, NULL, 0, NULL, NULL);
    }
    if (set) {
        lcfg_apply_set(&s, set);
    }
    if (lcfg_validate(&s, err, sizeof err) != 0) {
        printf("FEHLER: %s\n", err);
        return 1;
    }
    if (lcfg_profile_save(client, name, &s, err, sizeof err) != 0) {
        printf("FEHLER: %s\n", err);
        return 1;
    }
    printf("ok: Profil '%s' gespeichert (%ux%u, fps=%d, aspect=%d).\n", name,
           s.width, s.height, s.fps_limit, s.aspect_mode);
    return 0;
}

static int cli_list_profiles(const char *client_override)
{
    char client[1024], dflt[64];
    char names[64][64];
    int has_ldr, n, i;
    lcfg_find_client_dir(client_override, client, sizeof client, &has_ldr);
    n = lcfg_profile_list(client, names, 64);
    if (lcfg_profile_get_default(client, dflt, sizeof dflt) != 0) {
        dflt[0] = '\0';
    }
    printf("client: %s\nprofile: %d\n", client, n);
    for (i = 0; i < n; i++) {
        printf("  %s%s\n", names[i],
               strcmp(names[i], dflt) == 0 ? " (Standard)" : "");
    }
    if (dflt[0]) {
        printf("standard: %s\n", dflt);
    }
    return 0;
}

/* Schreibt user.cfg aus (Profil|user.cfg-Basis) + --set. 0 = ok. */
/* W419 CTRL-EXPORT: --controls-export OUT (wie der Knopf "Export...": aktives Profil + Steuerungswerte) bzw.
 * --controls-check DATEI (nur pruefen, nichts aendern). 0 = ok. */
static int cli_controls(const char *client_override, const char *exp, const char *chk)
{
    static lcx_data_t d;
    static launcher_settings_t s;
    char client[1024], upath[1200], pp[1200], err[400];
    int has_ldr, i, ui = 0;
    if (chk) {
        int rc = lcx_read_file(chk, &d, err, sizeof err);
        if (rc != LCX_OK) {
            printf("FEHLER (%d): %s\n", rc, err);
            return 1;
        }
        for (i = 0; i < d.n_set; i++) {
            char k[48];
            const char *eq = strchr(d.set[i], '=');
            if (eq && (size_t)(eq - d.set[i]) < sizeof k) {
                memcpy(k, d.set[i], (size_t)(eq - d.set[i]));
                k[eq - d.set[i]] = '\0';
                ui += lcx_set_is_ui(k);
            }
        }
        printf("OK: format %d, game %s, profile %s, %d settings (%d page, %d user.cfg), %d unknown ignored\n",
               d.format, d.game[0] ? d.game : "-", d.profile, d.n_set, ui, d.n_set - ui, d.unknown);
        return 0;
    }
    lcfg_find_client_dir(client_override, client, sizeof client, &has_ldr);
    if (!has_ldr) {
        printf("FEHLER: kein sb_ldr.exe in '%s' (Client-Ordner?).\n", client);
        return 1;
    }
    load_effective(client, &s, NULL, 0, NULL, NULL);
    memset(&d, 0, sizeof d);
    strcpy_s(d.profile, sizeof d.profile, s.input_profile[0] ? s.input_profile : LCFG_PROFILE_DEFAULT);
    if (lctrl_input_profile_path(client, d.profile, pp, sizeof pp) != 0 || lctrl_bind_load_file(pp, &d.bind) != 0) {
        printf("FEHLER: Profil '%s' nicht gefunden.\n", d.profile);
        return 1;
    }
    d.format = LCX_FORMAT;
    strcpy_s(d.launcher, sizeof d.launcher, lupd_version()[0] ? lupd_version() : "dev");
    strcpy_s(d.game, sizeof d.game, "sb");
    lcx_put_settings(&d, &s);
    lcfg_user_cfg_path(client, upath, sizeof upath);
    lcx_put_cfg(&d, upath);
    if (lcx_write_file(exp, &d) != 0) {
        printf("FEHLER: Datei nicht schreibbar.\n");
        return 1;
    }
    printf("OK: profile %s, %d settings exportiert.\n", d.profile, d.n_set);
    return 0;
}

/* W892 SHARE: --loadout-check DATEI - VT-Konfiguration nur pruefen (derselbe Leser wie Import...). 0 = ok. */
static int cli_loadout_check(const char *path)
{
    static lwj_doc_t d;
    wchar_t w[1100];
    int rc;
    u8_to_w(path, w, 1100);
    rc = lwj_read_file(w, &d);
    if (rc != LWJ_OK) {
        printf("FEHLER (%d): %s\n", rc, d.detail);
        return 1;
    }
    printf("OK: \"%s\" by \"%s\", %d sets, %d unknown ignored%s\n", d.name, d.author, d.n, d.unknown,
           d.credits[0] ? ", credits present" : "");
    return 0;
}

static int cli_write_user_cfg(const char *client_override,
                              const char *profile, const char *set)
{
    launcher_settings_t s;
    char client[1024], upath[1200], err[1024];
    int has_ldr;
    lcfg_find_client_dir(client_override, client, sizeof client, &has_ldr);
    if (!has_ldr) {
        printf("FEHLER: kein sb_ldr.exe in '%s' (Client-Ordner?).\n", client);
        return 1;
    }
    if (profile) {
        if (lcfg_profile_load(client, profile, &s, err, sizeof err) != 0) {
            printf("FEHLER: %s\n", err);
            return 1;
        }
    } else {
        load_effective(client, &s, NULL, 0, NULL, NULL);
    }
    if (set) {
        lcfg_apply_set(&s, set);
    }
    if (lcfg_validate(&s, err, sizeof err) != 0) {
        printf("FEHLER: %s\n", err);
        return 1;
    }
    lcfg_user_cfg_path(client, upath, sizeof upath); /* W150 USER-DATA */
    if (lcfg_save_user(upath, &s) != 0) {
        printf("FEHLER: user.cfg nicht schreibbar: %s\n", upath);
        return 1;
    }
    printf("ok: %s geschrieben (%ux%u, fps=%d, audio=%d/%d, aspect=%d)%s.\n",
           upath, s.width, s.height, s.fps_limit, s.audio, s.audio_live,
           s.aspect_mode, profile ? " (aus Profil)" : "");
    return 0;
}

/* W159: Start-Kommandozeile bauen (rein, testbar). set_args = --set-Kette
 * des Startwegs (Bildschirm: "vr_enable=0", VR: "vr_enable=1;vr_preview=..")
 * oder NULL/leer = ohne --set. Das --xbe-Argument liest der Client als ANSI
 * (argv): darum dieselbe ANSI-/Kurzname-Form wie in user.cfg (W82). */
void app_client_cmdline(const char *client_dir, const char *xbe_path,
                        const char *set_args, char *out, size_t cap)
{
    char exe[1200], acp[1024], xarg[1200];
    _snprintf_s(exe, sizeof exe, _TRUNCATE, "%s/sb_ldr.exe", client_dir);
    u8_to_acp(xbe_path, acp, sizeof acp);
    u8_from_acp(acp, xarg, sizeof xarg);
    /* Spieldaten-Pfade: user.cfg (media_root) + XBE zusaetzlich als
     * --xbe-Argument (Client-Flag, s. parse_cmdline in emu_main.c). */
    if (set_args && *set_args) {
        _snprintf_s(out, cap, _TRUNCATE, "\"%s\" --xbe \"%s\" --set \"%s\"",
                    exe, xarg, set_args);
    } else {
        _snprintf_s(out, cap, _TRUNCATE, "\"%s\" --xbe \"%s\"", exe, xarg);
    }
}

/* W159: --set-Kette je Startweg (rein, testbar). Bildschirm: VR immer aus,
 * egal was gespeichert ist. VR: an + Vorschau aus den Einstellungen. */
void app_vr_set_args(int vr, const char *vr_preview, char *out, size_t cap)
{
    if (!vr) {
        strcpy_s(out, cap, "vr_enable=0");
    } else {
        _snprintf_s(out, cap, _TRUNCATE, "vr_enable=1;vr_preview=%s",
                    (vr_preview && *vr_preview) ? vr_preview : "left");
    }
}

/* W159: OpenXR-Runtime vorhanden? 1 = ja (Manifest-Pfad in path_out),
 * 0 = nein. Liest NUR Registry ActiveRuntime wie der Client (vr.c,
 * 32-bit-Sicht) + Datei-Existenz (Attribute) - laedt nichts, aendert nichts.
 * Test-Haken: SB_TEST_XR_ABSENT=1 erzwingt "nein" (grauer VR-Knopf-Shot). */
int app_xr_runtime_present(char *path_out, size_t cap)
{
    HKEY k;
    DWORD type = 0, n;
    char json[1024], t[8];
    if (path_out && cap) {
        path_out[0] = '\0';
    }
    if (GetEnvironmentVariableA("SB_TEST_XR_ABSENT", t, sizeof t) > 0 &&
        t[0] == '1') {
        return 0;
    }
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Khronos\\OpenXR\\1", 0,
                      KEY_READ, &k) != ERROR_SUCCESS) {
        return 0;
    }
    n = sizeof json;
    if (RegQueryValueExA(k, "ActiveRuntime", NULL, &type, (LPBYTE)json, &n) !=
            ERROR_SUCCESS ||
        type != REG_SZ || !json[0]) {
        RegCloseKey(k);
        return 0;
    }
    RegCloseKey(k);
    /* Abgelaufener Eintrag (Manifest weg) zaehlt nicht. */
    if (GetFileAttributesA(json) == INVALID_FILE_ATTRIBUTES) {
        return 0;
    }
    if (path_out && cap) {
        strncpy_s(path_out, cap, json, cap - 1);
    }
    return 1;
}

/* W639 LAUNCHER-POLISH2: Spiel ohne sichtbares Konsolenfenster (Beschreibung launcher_app.h). sb_ldr.exe bleibt
 * ein Konsolenprogramm (run_once.ps1/acceptance lesen stdout/stderr unveraendert); CREATE_NO_WINDOW gibt ihm eine
 * Konsole ohne Fenster - printf/hlog laufen weiter, Fehlerdialoge (emu_user_error) und die Absturz-Karte des
 * Launchers (W279) sind davon unabhaengig. Kein SW_HIDE im STARTUPINFO: das Spielfenster erscheint normal. */
int g_app_show_console;

unsigned long app_client_spawn_flags(int show_console, int has_console)
{
    return (show_console || has_console) ? 0 : CREATE_NO_WINDOW;
}

unsigned long app_client_flags(void)
{
    return app_client_spawn_flags(g_app_show_console, GetConsoleWindow() != NULL);
}

/* W713 PROTON-DIAG: CreateProcess scheiterte - "Datei/Pfad nicht gefunden" verstaendlich (Ordner + Herkunft des
 * Client-Ordners, z. B. eingebauter Buildpfad), sonst wie bisher mit Fehlercode. GetLastError bleibt erhalten. */
static void app_launch_err(const char *client_dir, char *err, size_t errcap)
{
    DWORD e = GetLastError();
    if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND || e == ERROR_DIRECTORY) {
        _snprintf_s(err, errcap, _TRUNCATE, LT("app.launch_noldr"), client_dir,
                    lcfg_client_kind_name(lcfg_client_dir_kind()), e);
    } else {
        _snprintf_s(err, errcap, _TRUNCATE, LT("app.launch_fail"), e);
    }
    if (lst_plain_wine()) { /* W866 (#262): Kindprozess startet unter reinem Wine/Flatpak nicht -> Weg ueber Steam */
        strcat_s(err, errcap, " ");
        strcat_s(err, errcap, LT("gui.wine_steam_hint"));
    }
    SetLastError(e);
}

/* Client starten (CWD = Client-Ordner). 0 = ok, 1 = Fehler (Text in err).
 * W82: W-API (Pfade UTF-8). W159: set_args = --set-Kette des Startwegs
 * (Einzelstart-Override, user.cfg bleibt unveraendert). */
int app_launch_client_proc(const char *client_dir, const char *xbe_path,
                           const char *set_args, char *err, size_t errcap,
                           void **proc)
{
    char cmd[3600];
    unsigned long pid = 0;
    app_client_cmdline(client_dir, xbe_path, set_args, cmd, sizeof cmd);
    if (proc) {
        *proc = NULL;
    }
    if (!u8_CreateProcess(cmd, client_dir, app_client_flags(), 0, NULL, 0, &pid, proc)) {
        app_launch_err(client_dir, err, errcap); /* W713 */
        return 1;
    }
    _snprintf_s(err, errcap, _TRUNCATE, LT("app.launched"), pid);
    return 0;
}

/* W328: Start mit eigenem Umgebungsblock (SB_LOC_AUTH nur im Kindprozess). */
int app_launch_client_env(const char *client_dir, const char *xbe_path, const char *set_args,
                          const void *env_w, char *err, size_t errcap)
{
    return app_launch_client_env_proc(client_dir, xbe_path, set_args, env_w, err, errcap, NULL);
}

/* W522 CRASH-TELEMETRY: mit Prozess-Handle (Exitcode des LoC-Spiels einordnen) */
int app_launch_client_env_proc(const char *client_dir, const char *xbe_path, const char *set_args,
                               const void *env_w, char *err, size_t errcap, void **proc)
{
    char cmd[3600];
    unsigned long pid = 0;
    app_client_cmdline(client_dir, xbe_path, set_args, cmd, sizeof cmd);
    if (proc) {
        *proc = NULL;
    }
    if (!u8_CreateProcessEnv(cmd, client_dir, app_client_flags(), 0, NULL, 0, env_w, &pid, proc)) { /* W639 */
        app_launch_err(client_dir, err, errcap); /* W713 */
        return 1;
    }
    _snprintf_s(err, errcap, _TRUNCATE, LT("app.launched"), pid);
    return 0;
}

int app_launch_client_set(const char *client_dir, const char *xbe_path,
                          const char *set_args, char *err, size_t errcap)
{
    return app_launch_client_proc(client_dir, xbe_path, set_args, err, errcap, NULL);
}

/* W172/P7 + W231: Spielstand-Ordner wie der Client (hcfg.c: "HDD" im
 * Profil-/Portabel-Modus = <Datenordner>\hdd, sonst relativ zum Client). */
void app_hdd_base(const char *client_dir, const char *hdd_root, char *out, size_t cap)
{
    const char *h = hdd_root ? hdd_root : "";
    char p[1024];
    if (sb_userdata_mode() != SB_UD_LEGACY && strcmp(h, "HDD") == 0 &&
        sb_userdata_path_peek(SB_UD_HDD, p, sizeof p) == 1) {
        u8_from_acp(p, out, cap);
    } else if ((h[0] && h[1] == ':') || h[0] == '\\' || h[0] == '/') {
        strcpy_s(out, cap, h);
    } else {
        _snprintf_s(out, cap, _TRUNCATE, "%s\\%s", client_dir, h[0] ? h : "HDD");
    }
}

/* W231 US-LAUNCHER: --set-Zusatz der Spielfassung an set_args haengen
 * (US: allow_ntsc_u=1 solange experimental + getrennter Saveordner).
 * gi = Fassung (lcfg_game_info). 0 = ok, 1 = Fehler (Text in err). */
int app_edition_start_args(const char *client_dir, const launcher_settings_t *s,
                           const lcfg_gameinfo_t *gi, char *set_args, size_t cap,
                           char *err, size_t errcap)
{
    char base[1100], hdd[1200], acp[1200];
    if (!gi || gi->edition != LCFG_ED_US) {
        return 0;
    }
    app_hdd_base(client_dir, s->hdd_root, base, sizeof base);
    lcfg_hdd_for_edition(base, gi->edition, hdd, sizeof hdd);
    if (u8_to_acp(hdd, acp, sizeof acp) == 2 ||
        lcfg_edition_set_args(gi, acp, set_args, cap) != 0) {
        _snprintf_s(err, errcap, _TRUNCATE, LT("cfg.ansi"), LT("cfg.what_hdd"), hdd);
        return 1;
    }
    return 0;
}

int app_launch_client(const char *client_dir, const char *xbe_path,
                      char *err, size_t errcap)
{
    return app_launch_client_set(client_dir, xbe_path, NULL, err, errcap);
}

/* --start [--vr]: user.cfg schreiben + Client starten (mit --dry-run: nur
 * schreiben, nicht starten; die Start-Kommandozeile wird gezeigt). W159:
 * Bildschirm: --set vr_enable=0 (VR immer aus); --vr: vr_enable=1 +
 * Vorschau. 0 = ok. */
static const la_sel_t *g_cli_alpha; /* W272: --alpha-mission (NULL = normaler Start) */
static int cli_start(const char *client_override, const char *profile,
                     const char *set, int dry_run, int vr, int wait,
                     const char *replay, int replay_cam)
{
    launcher_settings_t s;
    lcfg_gameinfo_t gi;
    void *proc = NULL;
    char client[1024], upath[1200], err[1400], set_args[1600], cmd[3600];
    int has_ldr;
    lcfg_find_client_dir(client_override, client, sizeof client, &has_ldr);
    if (!has_ldr) {
        printf("FEHLER: kein sb_ldr.exe in '%s' (Client-Ordner?).\n", client);
        return 1;
    }
    if (profile) {
        if (lcfg_profile_load(client, profile, &s, err, sizeof err) != 0) {
            printf("FEHLER: %s\n", err);
            return 1;
        }
    } else {
        load_effective(client, &s, NULL, 0, NULL, NULL);
    }
    if (set) {
        lcfg_apply_set(&s, set);
    }
    if (lcfg_validate(&s, err, sizeof err) != 0) {
        printf("FEHLER: %s\n", err);
        return 1;
    }
    if (g_cli_alpha && la_cli_check(&s, g_cli_alpha) != 0) { /* W272: ungueltig -> nichts schreiben */
        return 3;
    }
    lcfg_user_cfg_path(client, upath, sizeof upath); /* W150 USER-DATA */
    if (lcfg_save_user(upath, &s) != 0) {
        printf("FEHLER: user.cfg nicht schreibbar: %s\n", upath);
        return 1;
    }
    /* W79: Spielerbetrieb (Replay/Turbo/Auto-Shots aus, echte Eingabe an). */
    if (lcfg_write_player_block(upath) != 0) {
        printf("FEHLER: Spielerbetrieb-Block nicht schreibbar: %s\n", upath);
        return 1;
    }
    printf("ok: %s geschrieben (%ux%u, fps=%d, aspect=%d, Spielerbetrieb).\n",
           upath, s.width, s.height, s.fps_limit, s.aspect_mode);
    app_vr_set_args(vr, s.vr_preview, set_args, sizeof set_args);
    lcfg_game_info(&s, &gi); /* W231 US-LAUNCHER */
    if (app_edition_start_args(client, &s, &gi, set_args, sizeof set_args, err,
                               sizeof err) != 0) {
        printf("FEHLER: %s\n", err);
        return 1;
    }
    printf("edition: %s%s\n", gi.edition == LCFG_ED_US ? "US (NTSC-U)" : "EU (PAL)",
           gi.needs_allow ? ", experimental (allow_ntsc_u=1)" : "");
    if (replay && *replay) { /* W254 REPLAY-LAUNCHER: wie "Play replay" im Fenster */
        char base[1100], hdd[1200], ra[200];
        wchar_t wh[1200], wid[40];
        app_hdd_base(client, s.hdd_root, base, sizeof base);
        lcfg_hdd_for_edition(base, gi.edition, hdd, sizeof hdd);
        u8_to_w(hdd, wh, 1200);
        u8_to_w(replay, wid, 40);
        if (strlen(replay) > 32 || !ls_replay_exists(wh, wid)) {
            printf("FEHLER: Replay '%s' nicht gefunden (UDATA/43430002/<id>/st00_0.rep).\n", replay);
            return 1;
        }
        ls_replay_set_args(wid, replay_cam, ra, sizeof ra);
        strcat_s(set_args, sizeof set_args, ";");
        strcat_s(set_args, sizeof set_args, ra);
        printf("replay: %s (experimentell)\n", ra);
    }
    if (g_cli_alpha) { /* W272 ALPHA-TEST: Testordner + Kette hinter der Fassung */
        int ar = la_cli_apply(client, &s, g_cli_alpha, dry_run, set_args, sizeof set_args);
        if (ar != 0) {
            return ar;
        }
    }
    {
        char xbe[1024]; /* W172: im Ordner-Modus abgeleitet */
        lcfg_xbe_effective(&s, xbe, sizeof xbe);
        strcpy_s(s.xbe_path, sizeof s.xbe_path, xbe);
    }
    app_client_cmdline(client, s.xbe_path, set_args, cmd, sizeof cmd);
    if (dry_run) {
        printf("dry-run: Client nicht gestartet (--dry-run).\n");
        printf("cmdline: %s\n", cmd);
        return 0;
    }
    { /* W857 (#253): Konsolenweg ohne Dialog - nur der Hinweis (Spiel endet sonst beim Schritt shader) */
        unsigned dhr = 0;
        char dver[24];
        int dst = lst_shader_check(&dhr, dver, sizeof dver);
        if (lst_shader_blocks(dst)) {
            printf("WARNING: shader compiler of Wine %s too old (%s, hr=0x%08X) - the game will stop at the step 'shader'. "
                   "Needs Wine 9.0 or newer, a current Proton, or 'winetricks d3dcompiler_47'.\n",
                   dver[0] ? dver : "?", sb_compat_dcomp_name(dst), dhr);
        }
    }
    if (app_launch_client_proc(client, s.xbe_path, set_args, err,
                               sizeof err, wait ? &proc : NULL) != 0) {
        printf("FEHLER: %s\n", err);
        return 1;
    }
    printf("%s\n", err);
    if (wait && proc) { /* W231: auf den Client warten, Exitcode deuten */
        DWORD code = 0;
        const char *k;
        WaitForSingleObject((HANDLE)proc, INFINITE);
        GetExitCodeProcess((HANDLE)proc, &code);
        CloseHandle((HANDLE)proc);
        k = lcfg_exit_msg_key(code, gi.edition);
        printf("client exit=%lu%s%s\n", (unsigned long)code, k ? ": " : "", k ? LT(k) : "");
        return code == 0 ? 0 : 2;
    }
    return 0;
}

/* Kleine argv-Aufteilung (mit "..."-Gruppen), ohne Shell-API. */
static char **split_args(const char *cmd, int *argc_out)
{
    static char buf[8192];
    static char *argv[256];
    int argc = 0;
    const char *p = cmd;
    char *w = buf;
    strcpy_s(buf, sizeof buf, cmd);
    p = buf;
    while (*p && argc < 255) {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (!*p) {
            break;
        }
        argv[argc++] = (char *)p;
        w = (char *)p;
        if (*p == '"') {
            p++;
            argv[argc - 1] = (char *)p;
            w = (char *)p;
            while (*p && *p != '"') {
                *w++ = *p++;
            }
            if (*p) {
                p++;
            }
        } else {
            while (*p && *p != ' ' && *p != '\t') {
                *w++ = *p++;
            }
        }
        if (*p) {
            p++;
        }
        *w = '\0';
    }
    argv[argc] = NULL;
    *argc_out = argc;
    return argv;
}

static void shot_dir(int argc, char **argv, gui_opts_t *o)
{
    const char *out = cli_value(argc, argv, "--shot-out");
    if (out && *out) {
        strcpy_s(o->out_dir, sizeof o->out_dir, out);
    } else if (u8_GetEnv("TEMP", o->out_dir, sizeof o->out_dir) == 0 ||
               !o->out_dir[0]) {
        strcpy_s(o->out_dir, sizeof o->out_dir, ".");
    }
}

/* W142: fehlender Sprachschluessel (sollte nie passieren: lang_check). */
static void app_lang_warn(const char *key)
{
    char b[160];
    _snprintf_s(b, sizeof b, _TRUNCATE, "Steelbound: Sprachschluessel fehlt: %s\n",
                key ? key : "?");
#if defined(SB_TEST_HOOKS) && SB_TEST_HOOKS /* W535 AVVT: Debug-Ausgabe nur in Entwickler-Builds */
    OutputDebugStringA(b);
#else
    (void)b;
#endif
}

int WINAPI WinMain(HINSTANCE h, HINSTANCE p, LPSTR cmd, int show)
{
    int argc = 0, rc;
    char **argv;
    const char *client_override, *profile;
    gui_opts_t o;
    static char u8cmd[8192];
    (void)h;
    (void)p;
    (void)cmd;
    (void)show;
    /* W332 SEC: DLLs nur aus System32 (keine untergeschobenen DLLs aus dem
     * Programm-/Arbeitsordner, z. B. Downloads). Statische Importe deckt der
     * Linker-Schalter /DEPENDENTLOADFLAG:0x800 ab (CMakeLists.txt). */
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    SetDllDirectoryW(L"");
    SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT);
    dpi_init();
    /* W82: Kommandozeile als UTF-16 holen (Pfade mit Umlauten). */
    w_to_u8(GetCommandLineW(), u8cmd, (int)sizeof u8cmd);
    argv = split_args(u8cmd, &argc);
    if (!argv || argc < 1) {
        return 1;
    }
#if SB_LAUNCHER_SELFTEST
    if (argc >= 2 && strcmp(argv[1], "--w713-child") == 0) { /* W713: Testprozess des Selbsttests (nur Test-Build) */
        return lst_child_main(argc, argv);
    }
#endif
    memset(&o, 0, sizeof o);
    o.page = -1;
    o.bg = -1;
    o.bind_sel = -1; /* W159: --bind-shot=vr waehlt das VR-Element */
    o.no_intro = cli_flag(argc, argv, "--no-intro"); /* W639: Fenster ohne Startanimation */
    {
        const char *d = cli_value(argc, argv, "--dpi");
        if (d) {
            o.force_dpi = atoi(d);
            if (o.force_dpi < 96 || o.force_dpi > 384) {
                o.force_dpi = 0;
            }
        }
    }
    { /* W309 FPS-MONITOR: simulierte Monitore fuer --ui-shot/--selftest (erster = Startmonitor) */
        const char *sm = cli_value(argc, argv, "--sim-monitors");
        if (sm) { strncpy_s(o.sim_mon, sizeof o.sim_mon, sm, _TRUNCATE); }
    }
    { /* W745: Schrift wie Windows 10/Server (ohne Segoe UI Variable) fuer Shots/Selbsttest nachstellen */
        const char *uf = cli_value(argc, argv, "--ui-font");
        if (uf) {
            if (strcmp(uf, "classic") != 0) {
                cli_console();
                printf("FEHLER: --ui-font braucht classic.\n");
                return 1;
            }
            o.font_classic = 1;
        }
    }
    { /* W745: Arbeitsflaeche fuer den Erststart nachstellen (Fenster nur, wenn es passt; CI-Runner 1024x728) */
        const char *sw = cli_value(argc, argv, "--sim-work");
        if (sw) {
            if (sscanf_s(sw, "%dx%d", &o.sim_work_w, &o.sim_work_h) != 2 || o.sim_work_w < 320 ||
                o.sim_work_h < 200) {
                cli_console();
                printf("FEHLER: --sim-work braucht WxH (z. B. 1024x728).\n");
                return 1;
            }
        }
    }
#if LCLI_DEV_TOOLS
    { /* W792 LAUNCHER-XMAS: Datum des Weihnachts-Skins nachstellen (nur Test-Launcher, Belegbilder/Selbsttest) */
        extern int g_xmas_sim;
        const char *sd = cli_value(argc, argv, "--sim-date");
        if (sd) {
            int ymd = xmas_parse_date(sd);
            if (!ymd) {
                cli_console();
                printf("FEHLER: --sim-date braucht JJJJ-MM-TT (z. B. 2026-12-15).\n");
                return 1;
            }
            g_xmas_sim = ymd;
        }
    }
#endif
    { /* W281 LAUNCHER-SIZE: Layout-Vorschau (Entwurf) - GUI und Shots */
        const char *lv = cli_value(argc, argv, "--layout");
        const char *sz = cli_value(argc, argv, "--ui-size");
        const char *wk = cli_value(argc, argv, "--work");
        if (lv) {
            if (llay_parse(lv) < 0) {
                cli_console();
                printf("FEHLER: --layout braucht 0|a|b.\n");
                return 1;
            }
            strncpy_s(o.layout, sizeof o.layout, lv, _TRUNCATE);
        }
        if (sz) {
            if (llay_size_parse(sz) < 0) {
                cli_console();
                printf("FEHLER: --ui-size braucht compact|normal|large.\n");
                return 1;
            }
            strncpy_s(o.ui_size, sizeof o.ui_size, sz, _TRUNCATE);
        }
        gui_layout_override(o.layout, o.ui_size);
        if (wk && sscanf_s(wk, "%dx%d", &o.lay_work_w, &o.lay_work_h) != 2) {
            o.lay_work_w = o.lay_work_h = 0;
        }
    }
    { /* W142: Sprache (lang/ neben der Exe; Code folgt aus cfg/--lang). */
        const char *lg = cli_value(argc, argv, "--lang");
        char exe[1024], ldir[1150];
        if (lg && *lg) {
            strncpy_s(o.lang, sizeof o.lang, lg, sizeof o.lang - 1);
        }
        if (u8_ExeDir(exe, sizeof exe)) {
            _snprintf_s(ldir, sizeof ldir, _TRUNCATE, "%s/lang", exe);
            sb_lang_init(ldir, "en");
        } else {
            sb_lang_init(NULL, "en");
        }
        sb_lang_set_warn(app_lang_warn);
        /* W543 AV-MOTW: Englisch steht nicht mehr in der Exe (lang/en.lang, SB_LANG_EN_FILE). Fehlt die Datei, sagt
         * das der normale Spielerstart (ohne Argumente) einmal; Tests/CLI laufen weiter (Schluessel statt Text). */
        if (sb_lang_en_count() == 0 && argc <= 1) {
            char cd[1024];
            int has_ldr = 0;
            lcfg_find_client_dir(NULL, cd, sizeof cd, &has_ldr);
            if (!has_ldr) {
                /* W866 (#262): weder Sprachdatei noch Spiel sichtbar - meist nur die Exe allein (Flatpak-Portal auf
                 * dem Steam Deck, Start aus dem ZIP). Klar sagen, was hilft, und beenden statt eines Fensters voller
                 * Schluessel, aus dem nichts startet. */
                static char t[2000];
                static wchar_t w[2000];
                lst_alone_text(lst_runtime_kind(), t, sizeof t);
                u8_to_w(t, w, 2000);
                MessageBoxW(NULL, w, L"Steelbound - files not found", MB_ICONERROR | MB_OK);
                return 1;
            }
            MessageBoxW(NULL, L"The file lang\\en.lang next to Steelbound.exe is missing or unreadable.\n"
                        L"Please extract the whole Steelbound package again.", L"Steelbound", MB_ICONWARNING | MB_OK);
        }
    }
    { /* W150 USER-DATA: Modus an den Client vererben (gleiche Datenorte) */
        char ev[32];
        DWORD en = GetEnvironmentVariableA("SB_USERDATA", ev, sizeof ev);
        if (en == 0 || en >= sizeof ev) {
            SetEnvironmentVariableA("SB_USERDATA", sb_userdata_mode_name(sb_userdata_mode()));
        }
    }
    client_override = cli_value(argc, argv, "--client-dir");
    profile = cli_value(argc, argv, "--profile");
    if (cli_flag(argc, argv, "--help") || cli_flag(argc, argv, "-h") ||
        cli_flag(argc, argv, "/?")) {
        cli_console();
        cli_usage();
        rc = 0;
    } else if (cli_flag(argc, argv, "--loctp-dummy")) { /* W336: Attrappe eines Clients (Selbsttest Testpartner) */
#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
        rc = loctp_dummy_main();
#else
        rc = 2;
#endif
    } else if (cli_flag(argc, argv, "--loctp-run")) { /* W336: Testpartner-Durchlauf ohne Fenster (Abnahme) */
        cli_console();
#if defined(SB_HAVE_LOCTP) && SB_HAVE_LOCTP
        rc = loctp_cli(client_override, argc, argv);
#else
        printf("loctp: in dieser Ausgabe nicht enthalten\n");
        rc = 2;
#endif
    } else if (cli_flag(argc, argv, "--camp-war-dump")) { /* W908: Kriegsanzeige gegen den Testweg (nur Loopback) */
        cli_console();
#if SB_LAUNCHER_SELFTEST
        rc = lcw_dump_cli();
#else
        printf("camp-war-dump: not included in this build (release)\n");
        rc = 2;
#endif
    } else if (cli_flag(argc, argv, "--camp-selftest")) { /* W827: nur die Faelle der Kampagnen-Daten (ohne Netz) */
        cli_console();
#if SB_LAUNCHER_SELFTEST
        {
            int cp = 0, cf = 0;
            lcw_selftest(&cp, &cf);
            lcp_selftest(&cp, &cf); /* W839 */
            ltr_selftest(&cp, &cf); /* W850 */
            printf("camp-selftest: %d PASS, %d FAIL\n", cp, cf);
            rc = cf ? 1 : 0;
        }
#else
        printf("selftest: not included in this build (release)\n");
        rc = 2;
#endif
    } else if (cli_value(argc, argv, "--gb-live-check")) { /* W892 N2: echter Lesetest (anonym, GET, nur Test-Launcher) */
        cli_console();
#if SB_LAUNCHER_SELFTEST
        {
            int lgb_live_check(const char *dir);
            rc = lgb_live_check(cli_value(argc, argv, "--gb-live-check")) ? 1 : 0;
            printf("gb-live-check: %s\n", rc ? "FAIL" : "OK");
        }
#else
        printf("gb-live-check: not included in this build (release)\n");
        rc = 2;
#endif
    } else if (cli_flag(argc, argv, "--gb-selftest")) { /* W650: nur die GameBanana-Faelle (schnell, ohne Netz) */
        cli_console();
#if SB_LAUNCHER_SELFTEST
        {
            int gp = 0, gf = 0;
            lgb_selftest(&gp, &gf);
            printf("gb-selftest: %d PASS, %d FAIL\n", gp, gf);
            rc = gf ? 1 : 0;
        }
#else
        printf("selftest: not included in this build (release)\n");
        rc = 2;
#endif
    } else if (cli_flag(argc, argv, "--selftest")) {
        cli_console();
#if SB_LAUNCHER_SELFTEST
        g_o_sim = o; /* W745: --dpi/--sim-monitors/--ui-font stellen eine andere Umgebung nach (z. B. CI-Runner) */
        if (o.force_dpi || o.sim_mon[0] || o.font_classic || o.sim_work_w) {
            printf("selftest: Umgebung nachgestellt: dpi %d, monitors '%s', work %dx%d, font %s\n", o.force_dpi,
                   o.sim_mon, o.sim_work_w, o.sim_work_h, o.font_classic ? "classic" : "system");
        }
        rc = cli_selftest(client_override);
#else
        /* W532 AVFP: Der ausgelieferte Release-Launcher enthaelt den Selbsttest nicht (Testvektoren wie
         * Attrappen-HTTP-Anfragen, Passwort-JSON und Schluessel sahen fuer Virenscanner-Heuristiken nach
         * Backdoor aus). make_alpha.py prueft denselben Stand mit einem nicht ausgelieferten Test-Build
         * (-DSB_LAUNCHER_SELFTEST=ON). */
        printf("selftest: not included in this build (release)\n");
        rc = 2;
#endif
    } else if (cli_flag(argc, argv, "--steelnet")) { /* W328: Pilotenkonto ohne Fenster (Durchspieltest) */
        cli_console();
#if LCLI_DEV_TOOLS
        {
            int ai;
            for (ai = 1; ai < argc && strcmp(argv[ai], "--steelnet") != 0; ai++) {
            }
            rc = lacc_cli(client_override, argc - ai - 1, argv + ai + 1);
        }
#else
        /* W532 AVFP: Konto-Kommandozeile (Login mit Passwort ueber stdin, Wiederherstellung, Loeschen) ist ein
         * Entwickler- und Betriebswerkzeug; im Release-Launcher gibt es dafuer die Konto-Seite. */
        printf("steelnet: command line not included in this build (release); use the Account page\n");
        rc = 2;
#endif
    } else if (cli_flag(argc, argv, "--update-check")) { /* W250: ein echter Abruf (Beleg) */
        const char *as = cli_value(argc, argv, "--as-version");
        lupd_res_t r;
        cli_console();
        lupd_fetch(as ? as : lupd_version(), &r);
        printf("Anfrage-Kopfzeilen:\n%s", r.req_headers);
        printf("update: eigene Version %s, HTTP %d, %u Bytes, neuestes Release %s%s -> %s%s%s\n",
               as ? as : (lupd_version()[0] ? lupd_version() : "(keine)"), r.http_status,
               (unsigned)r.bytes, r.rel.tag[0] ? r.rel.tag : "-", r.rel.prerelease ? " (Prerelease)" : "",
               r.result == LUPD_R_NEWER ? "NEUER" : r.result == LUPD_R_CURRENT ? "aktuell"
               : r.result == LUPD_R_NOVER ? "keine Release-Version" : r.result == LUPD_R_HTTP ? "HTTP-Fehler"
               : r.result == LUPD_R_NET ? "kein Netz" : "unlesbar",
               r.rel.url[0] ? ", Seite " : "", r.rel.url[0] ? (lupd_url_ok(r.rel.url) ? r.rel.url : "(abgelehnt)") : "");
        rc = r.result == LUPD_R_NEWER || r.result == LUPD_R_CURRENT ? 0 : 1;
    } else if (cli_value(argc, argv, "--check-image")) { /* W150 ISO-DIRECT */
        char m[1200];
        cli_console();
        rc = lcfg_image_check(cli_value(argc, argv, "--check-image"), m, sizeof m);
        printf("%s\n", m);
    } else if (cli_flag(argc, argv, "--pack-check")) { /* W582: Paketpruefung fuer externe Werkzeuge (Exit 0/1/2) */
        cli_console();
        rc = cli_pack_check(cli_value(argc, argv, "--pack-check"), cli_value(argc, argv, "--game"));
#if defined(SB_TEST_HOOKS) && SB_TEST_HOOKS
    } else if (cli_value(argc, argv, "--loc169-migrate")) { /* W414: Test-Haken (Entwickler-Build) - Einmal-Umstellung */
        int r414;
        cli_console();
        r414 = lgame_loc169_migrate(cli_value(argc, argv, "--loc169-migrate"));
        printf("loc169-migrate: %d (1 = umgestellt, 0 = nichts zu tun, -1 = Fehler)\n", r414);
        rc = r414 < 0 ? 1 : 0;
    } else if (cli_value(argc, argv, "--intro-wav")) { /* W648: Test-Haken (Entwickler-Build) - Startsound als WAV */
        cli_console();
        rc = gui_intro_wav(cli_value(argc, argv, "--intro-wav"));
        printf("intro-wav: %s -> %s\n", rc ? "FEHLER" : "ok", cli_value(argc, argv, "--intro-wav"));
#endif
    } else if (cli_flag(argc, argv, "--lx-probe")) { /* W755 LINUX-SETUP: Assistent-Pruefung ohne Fenster (Linux-Bank) */
        cli_console();
        rc = gui_lx_probe_cli(cli_flag(argc, argv, "--lx-start"));
    } else if (cli_flag(argc, argv, "--shader-check")) { /* W857 (#253): Shader-Compiler des Prefix (Linux-Bank, Support) */
        unsigned hr = 0;
        char ver[24];
        int st;
        cli_console();
        st = lst_shader_check(&hr, ver, sizeof ver);
        printf("SHADER-CHECK wine=%s compiler=%s hr=0x%08X start=%s\n", ver[0] ? ver : "-", sb_compat_dcomp_name(st), hr,
               lst_shader_blocks(st) ? "stops-at-shader (needs Wine 9.0+ or winetricks d3dcompiler_47)" : "ok");
        rc = lst_shader_blocks(st) ? 1 : 0;
    } else if (cli_flag(argc, argv, "--diag-package")) { /* W279 DIAG-CRASH: Diagnosepaket ohne Fenster */
        cli_console();
        rc = gui_diag_package_cli(client_override);
    } else if (cli_flag(argc, argv, "--userdata")) { /* W150 USER-DATA */
        static const char *const kn[7] = { "root", "user.cfg", "hdd", "packs", "shadercache", "logs", "crash" };
        char p[1024];
        int k;
        cli_console();
        printf("Modus: %s (Quelle %s)\n", sb_userdata_mode_name(sb_userdata_mode()), sb_userdata_mode_source());
        for (k = 0; k < 7; k++) {
            if (sb_userdata_path_peek((sb_ud_kind_t)k, p, sizeof p) == 1) {
                printf("  %-12s %s\n", kn[k], p);
            }
        }
        rc = sb_userdata_selftest(p, sizeof p);
        printf("%s\n", p);
    } else if (cli_flag(argc, argv, "--check")) {
        cli_console();
        rc = cli_check(client_override, profile);
    } else if (cli_flag(argc, argv, "--list-profiles")) {
        cli_console();
        rc = cli_list_profiles(client_override);
    } else if (cli_value(argc, argv, "--save-profile")) {
        cli_console();
        rc = cli_save_profile(client_override,
                              cli_value(argc, argv, "--save-profile"), profile,
                              cli_value(argc, argv, "--set"));
    } else if (cli_flag(argc, argv, "--save-profile")) {
        cli_console();
        printf("FEHLER: --save-profile braucht einen Namen.\n");
        rc = 1;
    } else if (cli_flag(argc, argv, "--gui-start-dry")) {
        cli_console();
        o.shot = 4;
        { /* W272: Startweg "Start test" (Trockenlauf) */
            la_sel_t as;
            if (cli_alpha(argc, argv, &as)) {
                o.alpha_on = 1;
                o.alpha_mission = as.mission;
                o.alpha_vt = as.vt;
                o.alpha_diff = as.diff;
                o.alpha_skip = as.skip_intro;
            }
        }
        if (cli_value(argc, argv, "--replay")) { /* W254: Startweg "Play replay" (Trockenlauf) */
            strcpy_s(o.replay, sizeof o.replay, cli_value(argc, argv, "--replay"));
            o.replay_cam = cli_value(argc, argv, "--replay-camera")
                               ? atoi(cli_value(argc, argv, "--replay-camera")) : -1;
            if (cli_value(argc, argv, "--video")) { /* W255: Startweg "Export video" (Trockenlauf, Standardordner) */
                strcpy_s(o.video, sizeof o.video, cli_value(argc, argv, "--video"));
            }
        }
        rc = gui_main(client_override, &o);
    } else if (cli_flag(argc, argv, "--start") && cli_value(argc, argv, "--game") &&
               lgame_from_key(cli_value(argc, argv, "--game")) == LGAME_LOC) {
        /* W276 LOC-LAUNCH: Line of Contact startet der Client noch nicht ->
         * Meldung statt Startversuch (Exit 3); nichts wird geschrieben. */
        char m[600];
        cli_console();
        if (cli_value(argc, argv, "--lang")) {
            sb_lang_set(cli_value(argc, argv, "--lang"));
        }
        if (lgame_loc_start_gate(NULL, m, sizeof m) == 0) {
            strncpy_s(m, sizeof m, LT("gui.loc_start_noimg"), _TRUNCATE);
        }
        printf("%s\n", m);
        rc = 3;
    } else if (cli_flag(argc, argv, "--start")) {
        la_sel_t as; /* W272: --alpha-mission N [--alpha-vt V] [--alpha-diff D] [--alpha-skip-intro] */
        cli_console();
        g_cli_alpha = cli_alpha(argc, argv, &as) ? &as : NULL;
        rc = cli_start(client_override, profile, cli_value(argc, argv, "--set"),
                       cli_flag(argc, argv, "--dry-run"),
                       cli_flag(argc, argv, "--vr"),
                       cli_flag(argc, argv, "--wait"), /* W231 */
                       cli_value(argc, argv, "--replay"), /* W254 */
                       cli_value(argc, argv, "--replay-camera")
                           ? atoi(cli_value(argc, argv, "--replay-camera")) : -1);
    } else if (cli_value(argc, argv, "--write-user-profile")) {
        cli_console();
        rc = cli_write_user_profile(
            client_override, cli_value(argc, argv, "--write-user-profile"),
            cli_value(argc, argv, "--from"), cli_value(argc, argv, "--set-bind"),
            cli_flag(argc, argv, "--force"));
    } else if (cli_flag(argc, argv, "--controls-fuzz") || cli_value(argc, argv, "--controls-fuzz")) {
        char why[400];
        long st[2];
        const char *nv = cli_value(argc, argv, "--controls-fuzz"), *sv = cli_value(argc, argv, "--seed");
        long nn = nv && atol(nv) > 0 ? atol(nv) : 200000;
        unsigned sd = sv ? (unsigned)strtoul(sv, NULL, 0) : 0x430u;
        cli_console(); /* W430 CTRL-IMPORT-FUZZ */
#if LCLI_DEV_TOOLS
        rc = w430_ctrl_fuzz(nn, sd, why, sizeof why, st);
        if (rc) { printf("FUND: %s\n", why); }
        else { printf("OK: %ld Mutationen (Seed %u): %ld Importe, %ld abgelehnt\n", nn, sd, st[0], st[1]); }
#else
        (void)nn; (void)sd; (void)why; (void)st;
        printf("controls-fuzz: not included in this build (release)\n");
        rc = 2;
#endif
    } else if (cli_value(argc, argv, "--controls-export") || cli_value(argc, argv, "--controls-check")) {
        cli_console(); /* W419 CTRL-EXPORT */
        rc = cli_controls(client_override, cli_value(argc, argv, "--controls-export"),
                          cli_value(argc, argv, "--controls-check"));
    } else if (cli_value(argc, argv, "--loadout-check")) {
        cli_console(); /* W892 SHARE */
        rc = cli_loadout_check(cli_value(argc, argv, "--loadout-check"));
    } else if (cli_flag(argc, argv, "--write-user-cfg")) {
        cli_console();
        rc = cli_write_user_cfg(client_override, profile,
                                cli_value(argc, argv, "--set"));
    } else if (cli_flag(argc, argv, "--bind-shot") ||
               cli_value(argc, argv, "--bind-shot")) {
        const char *bv = cli_value(argc, argv, "--bind-shot");
        cli_console();
        o.shot = 3;
        if (bv && strcmp(bv, "vr") == 0) { /* W159: VR-Gruppe in Sicht */
            o.bind_sel = lctrl_bind_elem_index("vr_recenter");
        } else if (bv && strcmp(bv, "vrdev") == 0) { /* W560: Zentrieren auf Pad/Joystick/Original-Controller */
            o.bind_sel = lctrl_bind_elem_index("vr_recenter");
            o.bind_vrdemo = 1;
        } else if (bv && strcmp(bv, "joy") == 0) { /* W226: HOTAS-Beispiel */
            o.bind_sel = lctrl_bind_elem_index("pedal_r");
            o.bind_joydemo = 1;
        } else if (bv && strcmp(bv, "stick") == 0) { /* W271: Stick-Modus-Beispiel */
            o.bind_sel = lctrl_bind_elem_index("aim_x");
            o.bind_stickdemo = 1;
        } else if (bv && strcmp(bv, "wheel") == 0) { /* W260: Mausrad-Beispiel */
            o.bind_sel = lctrl_bind_elem_index("tuner.up");
            o.bind_wheeldemo = 1;
        } else if (bv && strcmp(bv, "combo") == 0) { /* W365: Kombination + Tastenname */
            o.bind_sel = lctrl_bind_elem_index("bi1");
            o.bind_combodemo = 1;
        } else if (bv && strcmp(bv, "gearz") == 0) { /* W546 (#124): Ganghebel aus Achsen-Zonen */
            o.bind_sel = lctrl_bind_elem_index("gear.1");
            o.bind_gearzdemo = 1;
        } else if (bv && strcmp(bv, "togstate") == 0) { /* W552 (#127): Kippschalter mit Zustand */
            o.bind_sel = lctrl_bind_elem_index("bi35");
            o.bind_togdemo = 1;
        } else if (bv) {
            o.bind_sel = lctrl_bind_elem_index(bv);
        }
        o.bind_learn = cli_flag(argc, argv, "--bind-learn"); /* W228 */
        shot_dir(argc, argv, &o);
        rc = gui_main(client_override, &o);
#if SB_LAUNCHER_SELFTEST
    } else if (cli_flag(argc, argv, "--loadouts-apply") || cli_flag(argc, argv, "--loadouts-undo")) {
        /* W873: Community-Bewaffnungen in eine Test-HDD schreiben bzw. zuruecknehmen (Abnahme auf einer Kopie eines
         * Test-Spielstands), gleicher Kern wie "Apply now"/"Undo", nur Test-Launcher */
        extern int lwpl_cli(int undo, const char *hdd_u8, const char *table_u8);
        const int undo = cli_flag(argc, argv, "--loadouts-undo");
        int ai;
        cli_console();
        for (ai = 1; ai < argc && strcmp(argv[ai], undo ? "--loadouts-undo" : "--loadouts-apply") != 0; ai++) {
        }
        rc = lwpl_cli(undo, ai + 1 < argc ? argv[ai + 1] : NULL, ai + 2 < argc ? argv[ai + 2] : NULL);
    } else if (cli_flag(argc, argv, "--hangar-apply")) {
        /* W897 HANGAR: Spielpruefung auf einer Test-HDD - Livery + Waffensaetze mit demselben Kern wie der Hangar
         * (Werkstabelle aus dem angegebenen Abbild), nur Test-Launcher:
         * --hangar-apply <hdd> <image> <vt> <file.sbcolors.json> [<file.sbloadout.json>] */
        extern int w897_cli_apply(int argc, char **argv, int ai);
        int ai;
        cli_console();
        for (ai = 1; ai < argc && strcmp(argv[ai], "--hangar-apply") != 0; ai++) {
        }
        rc = w897_cli_apply(argc, argv, ai + 1);
    } else if (cli_flag(argc, argv, "--hangar-weapon-demo")) {
        /* W897 2d: Spielpruefung - Waffensaetze im Weapon shop bauen (offscreen, eigener TEMP-Ordner) und als Datei
         * ausgeben, ungueltigen Satz ablehnen: --hangar-weapon-demo <outdir> */
        extern int w897_cli_weapon(int argc, char **argv, int ai);
        int ai;
        cli_console();
        for (ai = 1; ai < argc && strcmp(argv[ai], "--hangar-weapon-demo") != 0; ai++) {
        }
        rc = w897_cli_weapon(argc, argv, ai + 1);
    } else if (cli_flag(argc, argv, "--hangar-pack-check")) {
        /* W913 COLOR-PACK: Farbpaket pruefen, wie Share packs packen, Import/Library/Anwenden/Undo an Test-Piloten
         * (offscreen, eigener TEMP-Ordner): --hangar-pack-check <file.sbcolors.json> <outdir> [<image>] */
        extern int w913_cli_pack(int argc, char **argv, int ai);
        int ai;
        cli_console();
        for (ai = 1; ai < argc && strcmp(argv[ai], "--hangar-pack-check") != 0; ai++) {
        }
        rc = w913_cli_pack(argc, argv, ai + 1);
    } else if (cli_flag(argc, argv, "--hangar-paint-demo")) {
        /* W897 2b: Spielpruefung - Livery im Paint shop bauen (offscreen, eigener TEMP-Ordner) und fuer neue Piloten
         * anwenden, Dateien fuer den Spiellauf ausgeben: --hangar-paint-demo <image> <outdir> */
        extern int w897_cli_paint(int argc, char **argv, int ai);
        int ai;
        cli_console();
        for (ai = 1; ai < argc && strcmp(argv[ai], "--hangar-paint-demo") != 0; ai++) {
        }
        rc = w897_cli_paint(argc, argv, ai + 1);
    } else if (cli_flag(argc, argv, "--insig-write")) {
        /* W554: Test-HDD mit einem Abzeichen fuellen (Abnahme "Spiel laedt das Abzeichen"), nur Test-Launcher */
        extern int insig_cli_write(const char *hdd_u8, int slot, const char *img_u8);
        int ai;
        cli_console();
        for (ai = 1; ai < argc && strcmp(argv[ai], "--insig-write") != 0; ai++) {
        }
        rc = insig_cli_write(ai + 1 < argc ? argv[ai + 1] : NULL, ai + 2 < argc ? atoi(argv[ai + 2]) : -1,
                             ai + 3 < argc ? argv[ai + 3] : NULL);
#endif
    } else if (cli_flag(argc, argv, "--insig-shot") || cli_value(argc, argv, "--insig-shot")) {
        /* W554 INSIGNIA-EDITOR; W928: Hangar-Seite Insignia offscreen (Beispielplaetze, keine Spielstaende) */
        const char *iv = cli_value(argc, argv, "--insig-shot");
        cli_console();
        o.shot = 7;
        strncpy_s(o.state, sizeof o.state, (iv && strcmp(iv, "import") == 0) ? "import" :
                  (iv && strcmp(iv, "import_logo") == 0) ? "import_logo" : (iv && strcmp(iv, "export") == 0) ? "export" :
                  (iv && strcmp(iv, "pack") == 0) ? "pack" : (iv && strcmp(iv, "nomark") == 0) ? "nomark" :
                  (iv && strcmp(iv, "help") == 0) ? "help" : "edit", _TRUNCATE); /* W560: import_logo; W928: export, pack; W936: nomark, help */
        shot_dir(argc, argv, &o);
        rc = gui_main(client_override, &o);
    } else if (cli_flag(argc, argv, "--joy-shot")) {
        /* W221 HOTAS: Joystick-Dialog offscreen (Beispielgeraete, nie sichtbar) */
        cli_console();
        o.shot = 6;
        o.joy_cal = cli_flag(argc, argv, "--joy-cal"); /* W312: Kalibrierzustand */
        shot_dir(argc, argv, &o);
        rc = gui_main(client_override, &o);
    } else if (cli_value(argc, argv, "--assist-shot")) {
        /* W143: Offscreen-Shot des Controller-Assistenten (nie sichtbar). */
        static const char *const modes[8] = { "live", "test", "result",
                                              "cal", "lamps", "gamepad",
                                              "nodev", "alle" };
        const char *v = cli_value(argc, argv, "--assist-shot");
        const char *fx = cli_value(argc, argv, "--fixture");
        int i, ok = 0;
        cli_console();
        for (i = 0; i < 8; i++) {
            if (strcmp(v, modes[i]) == 0) {
                ok = 1;
            }
        }
        if (!ok) {
            printf("FEHLER: --assist-shot braucht live|test|result|cal|"
                   "lamps|gamepad|nodev|alle.\n");
            return 1;
        }
        o.shot = 5;
        strcpy_s(o.assist_mode, sizeof o.assist_mode, v);
        if (fx && *fx) {
            strcpy_s(o.assist_fixture, sizeof o.assist_fixture, fx);
        }
        shot_dir(argc, argv, &o);
        rc = gui_main(client_override, &o);
    } else if (cli_value(argc, argv, "--ui-shot") ||
               cli_flag(argc, argv, "--ui-shot")) {
        /* W171 LAUNCHER-P2P3: 7 Seiten, alte Namen als Aliase */
        const char *v = cli_value(argc, argv, "--ui-shot");
        const char *bg = cli_value(argc, argv, "--bg");
        const char *st = cli_value(argc, argv, "--state");
        cli_console();
        o.shot = 2;
        if (v && strcmp(v, "alle") != 0) {
            o.page = gui_page_from_name(v);
            if (o.page < 0) {
                printf("FEHLER: --ui-shot braucht play|display|graphics|packs|mods|interface|"
                       "controls|audio|music|photos|extras|advanced|multiplayer|tools|testtools|alle (alt: start|grafik|remaster|"
                       "ton|steuerung|profile|pfade|alpha).\n"); /* W573: interface, tools (LoC), testtools; W601: music;
                                                                 * W666: extras (SB); W929: photos */
                return 1;
            }
        }
        if (st) {
            if (!gui_state_known(st)) {
                printf("FEHLER: --state braucht nodata|fullscreen|window43|ready|img_*|"
                       "controller|custom|diag.\n");
                return 1;
            }
            strncpy_s(o.state, sizeof o.state, st, _TRUNCATE);
        }
        if (bg) {
            if (strcmp(bg, "beide") == 0) {
                o.bg_both = 1;
            } else {
                o.bg = atoi(bg) ? 1 : 0;
            }
        }
        shot_dir(argc, argv, &o);
        rc = gui_main(client_override, &o);
    } else if (cli_value(argc, argv, "--shot") ||
               cli_flag(argc, argv, "--shot")) {
        const char *v = cli_value(argc, argv, "--shot");
        cli_console();
        o.shot = 1;
        if (v && strcmp(v, "alle") != 0) {
            o.page = atoi(v);
            if (o.page < 0 || o.page >= gui_page_count()) {
                printf("FEHLER: --shot braucht 0..7 oder 'alle'.\n");
                return 1;
            }
        }
        shot_dir(argc, argv, &o);
        rc = gui_main(client_override, &o);
    } else {
        rc = gui_main(client_override, &o);
    }
    return rc;
}
