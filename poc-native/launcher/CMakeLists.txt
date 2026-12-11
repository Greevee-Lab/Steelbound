cmake_minimum_required(VERSION 3.24)
project(sb_launcher C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "sb_launcher braucht 32-bit: -A Win32 (wie der Harness)")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Startanwendung (A10, W26/W47): schreibt user.cfg neben sb_native.cfg und
# startet sb_ldr.exe. Win32 + CRT ok (kein XBE-Mapping hier).
# W47: Tab-Seiten (Bildformat/Profile/Steuerung) brauchen comctl32.
# W78: Steuerung (launcher_ctrl.c) + unveraendertes input_sbc_usb.c aus dem
# Harness (nur einkompiliert: SBC-Status exakt wie der Client).
# W221 HOTAS: input_joy.c (DirectInput 8, dinput8.dll dynamisch, keine Lib).
# W82: neue Oberflaeche (launcher_gui.c, W-API, randlos, WIC-Hintergrund),
# UTF-8-Schicht (launcher_u8.c), Manifest
# (Common Controls v6, Per-Monitor-DPI v2).
# W116 EDITIONS: private (Standard) | community. community: kein
# Buildzeit-Pfad zum Harness (Client-Suche nur --client-dir/SB_HARNESS_DIR/
# Exe-Ordner), SB_EDITION_COMMUNITY=1, /PDBALTPATH. Beide Editionen liefern
# das Hintergrundbild aus (W178 COMM-BG: Eigentum des Projektinhabers; seit W535 als Datei res/launcher_bg.png).
set(SB_EDITION "private" CACHE STRING "Edition: private | community")
set_property(CACHE SB_EDITION PROPERTY STRINGS private community)
if(SB_EDITION STREQUAL "community")
  set(SB_EDITION_COMMUNITY 1)
elseif(SB_EDITION STREQUAL "private")
  set(SB_EDITION_COMMUNITY 0)
else()
  message(FATAL_ERROR "SB_EDITION muss private oder community sein (ist: ${SB_EDITION})")
endif()
message(STATUS "SB_EDITION=${SB_EDITION}")
# W353 LOC-DURCHSTICH / W389 RELEASE-030: SB_LOC_PLAY gibt in der Community-Ausgabe den LoC-Start frei.
# Seit 0.3.0 Standard an (LoC fuer alle); -DSB_LOC_PLAY=OFF = Notschalter (LoC-Start grau).
# Interne Ausgabe: LoC-Start immer frei.
option(SB_LOC_PLAY "W389: LoC-Start in der Community-Ausgabe (Standard an; OFF = grau, Notschalter)" ON)
message(STATUS "SB_LOC_PLAY=${SB_LOC_PLAY}")
# W538 AVLINK: Debug-Infos der ausgelieferten Exes (community: sb_launcher, sb_account). Vergleich auf VirusTotal,
# danach wird die Siegervariante mit einer Zeile Standard (BERICHT_M2 W538):
#   full  = Stand W513 (bis 27.11. Standard): /Zi /DEBUG:FULL /OPT:REF /OPT:ICF, CodeView-Name per /PDBALTPATH:%_PDB%
#           (kommt ueber MSBuild als "%%%<ziel>.pdb%%%" in der Exe an)
#   off   = (Standard seit 27.11.) ohne /Zi und /DEBUG (Linker-Standard /OPT:REF,ICF; kein CodeView-Eintrag, keine PDB) wie 0.6.1;
#           dafuer /MAP (Modul+RVA aus der Absturz-Telemetrie aufloesbar, aendert die Exe nicht)
#   name  = wie full, CodeView-Name aber woertlich <ziel>.pdb (ohne Pfad, ohne %-Reste)
#   noref = /Zi /DEBUG:FULL mit /OPT:NOREF /OPT:NOICF (Linker-Standard bei /DEBUG)
set(SB_RELEASE_DEBUGINFO "off" CACHE STRING "W538: Debug-Infos der Release-Exes: full | off | name | noref (Standard off seit 27.11.: VT-Test V1 ohne Bitdefender-Treffer)")
set_property(CACHE SB_RELEASE_DEBUGINFO PROPERTY STRINGS full off name noref)
if(NOT SB_RELEASE_DEBUGINFO MATCHES "^(full|off|name|noref)$")
  message(FATAL_ERROR "SB_RELEASE_DEBUGINFO muss full, off, name oder noref sein (ist: ${SB_RELEASE_DEBUGINFO})")
endif()
if(SB_EDITION_COMMUNITY)
  message(STATUS "SB_RELEASE_DEBUGINFO=${SB_RELEASE_DEBUGINFO}")
endif()
function(sb_release_debuginfo t)
  if(SB_RELEASE_DEBUGINFO STREQUAL "off")
    target_link_options(${t} PRIVATE "/MAP")
    return()
  endif()
  if(SB_RELEASE_DEBUGINFO STREQUAL "name")
    target_link_options(${t} PRIVATE "/PDBALTPATH:$<TARGET_FILE_BASE_NAME:${t}>.pdb")  # W639: Ausgabename (Steelbound)
  else()
    target_link_options(${t} PRIVATE "/PDBALTPATH:%_PDB%")
  endif()
  target_compile_options(${t} PRIVATE /Zi)
  if(SB_RELEASE_DEBUGINFO STREQUAL "noref")
    target_link_options(${t} PRIVATE /DEBUG:FULL /OPT:NOREF /OPT:NOICF)
  else()
    target_link_options(${t} PRIVATE /DEBUG:FULL /OPT:REF /OPT:ICF)
  endif()
endfunction()

# W142 L10N-EN: eingebautes Englisch (sb_lang_en.inc aus en.lang).
# W543 AV-MOTW: der Launcher selbst baut es nicht mehr ein (SB_LANG_EN_FILE=1 unten: lang/en.lang neben der Exe, liegt
# im Paket). Die .inc wird weiter erzeugt (lang_gen prueft en.lang: doppelte/leere Schluessel).
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(SB_LANG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../lang)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SB_LANG_DIR}/en.lang)
execute_process(
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../harness/scripts/lang_gen.py
    ${SB_LANG_DIR}/en.lang ${CMAKE_CURRENT_BINARY_DIR}/sb_lang_en.inc
  RESULT_VARIABLE SB_LANG_GEN_RC)
if(NOT SB_LANG_GEN_RC EQUAL 0)
  message(FATAL_ERROR "lang_gen.py scheiterte (en.lang pruefen)")
endif()

# W755 LINUX-SETUP: der Einrichtungsassistent (nur unter Wine/Proton) startet nur die mitgelieferte Bridge, und nur,
# wenn Groesse und SHA-256 zu genau dieser Fassung passen (gegen ausgetauschte Dateien). Die udev-Regel wird nicht
# aus einer Datei kopiert, sondern als feste Zeile ins Programm gebaut (root liest nie eine vom Nutzer beschreibbare
# Datei). Beides kommt aus tools/linux (eol=lf, im Paket byte-gleich, make_alpha.py).
set(SB_LX_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../tools/linux)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${SB_LX_DIR}/sbc-bridge.py ${SB_LX_DIR}/60-steel-battalion-controller.rules)
file(SHA256 ${SB_LX_DIR}/sbc-bridge.py SB_LX_BRIDGE_SHA256)
file(SIZE ${SB_LX_DIR}/sbc-bridge.py SB_LX_BRIDGE_SIZE)
file(STRINGS ${SB_LX_DIR}/60-steel-battalion-controller.rules SB_LX_RULE REGEX "^SUBSYSTEM==")
list(LENGTH SB_LX_RULE SB_LX_RULE_N)
if(NOT SB_LX_RULE_N EQUAL 1 OR SB_LX_RULE MATCHES "['\\\\$`]")
  message(FATAL_ERROR "60-steel-battalion-controller.rules: genau eine Regelzeile ohne ' \\ $ ` erwartet")
endif()
string(REPLACE "\"" "\\\"" SB_LX_RULE_C "${SB_LX_RULE}")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/lx_bundle.h CONTENT
"/* generated by CMake (W755) from tools/linux - do not edit */
#define LX_BRIDGE_SHA256 \"@SB_LX_BRIDGE_SHA256@\"
#define LX_BRIDGE_SIZE @SB_LX_BRIDGE_SIZE@
#define LX_UDEV_RULE \"@SB_LX_RULE_C@\"
" @ONLY)

# W162 FIX-SMALL: res/bg_nutzer.png ist per LFS versioniert (*.png) und liegt
# in Worktrees nur als Zeiger vor (WIC-Dekodierung + Selbsttest 23 schlagen
# dann fehl). In dem Fall das PNG zur Konfigurierungszeit aus dem direkt
# versionierten WebP erzeugen (Ablage im Build-Ordner, Quelle unangetastet;
# convert_bg.py ist byte-identisch zum eingecheckten PNG).
# W535 AVVT: Das Bild ist keine Ressource mehr (VirusTotal: .rsrc-Block mit hoher Entropie -> "obfuscated"),
# sondern liegt als Datei res/launcher_bg.png neben Steelbound.exe (bis W639 sb_launcher.exe) (POST_BUILD unten; Release-Paket:
# make_alpha.py). Fehlt die Datei, zeichnet der Launcher den einfarbigen Verlauf (wie Schalter "Hintergrund aus").
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/res/bg_nutzer.png)
set(SB_BG_PNG ${CMAKE_CURRENT_SOURCE_DIR}/res/bg_nutzer.png)
file(READ ${SB_BG_PNG} SB_BG_HEAD LIMIT 80)
if(SB_BG_HEAD MATCHES "git-lfs.github.com/spec/v1")
  message(STATUS "bg_nutzer.png ist LFS-Zeiger, erzeuge aus WebP (convert_bg.py)")
  execute_process(
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/res/convert_bg.py
      ${CMAKE_CURRENT_BINARY_DIR}/bg_nutzer.png
    RESULT_VARIABLE SB_BG_GEN_RC)
  if(NOT SB_BG_GEN_RC EQUAL 0)
    message(FATAL_ERROR "convert_bg.py scheiterte (Pillow mit WebP noetig)")
  endif()
  set(SB_BG_PNG ${CMAKE_CURRENT_BINARY_DIR}/bg_nutzer.png)
endif()

add_executable(sb_launcher WIN32
  src/launcher_saves.c
  src/launcher.c
  src/launcher_gui.c
  src/launcher_gui_draw.c
  src/launcher_gui_settings.c
  src/launcher_gui_help.c
  src/launcher_gui_bind.c
  src/launcher_gui_gearz.c # W546 (#124) GEAR-ZONES: Ganghebel aus Achsen-Zonen
  src/launcher_gui_insig.c # W554 INSIGNIA-EDITOR: Dialog Abzeichen (W573: LoC > Tools)
  src/launcher_gui_iface.c # W573 LAUNCHER-TIDY: Seiten Interface (Vorschau, overlay_theme_tab.h) und Tools
  src/launcher_gui_music.c # W601 BOOMBOX-OWN: Seite Music (eigene Musik auf der BOOM BOX)
  src/launcher_gui_monq.c # W626 GFX-SIMPLE: Vorschau "Monitor image" (eigene Testgrafik, keine Spielbilder)
  src/launcher_gui_gbanana.c # W650 PACK-MGR: Packs > Community (GameBanana)
  src/launcher_gui_msg.c # W632 LAUNCHER-DIALOG: Rueckfragen/Hinweise/Fehler im Launcher-Stil statt MessageBox
  src/launcher_insig.c # W554: Abzeichen-Dateien lesen/schreiben/importieren (ohne Fenster)
  src/launcher_gui_assist.c
  src/launcher_gui_content.c
  src/launcher_gui_loc.c
  src/launcher_gui_hub.c
  src/launcher_gui_netrep.c # W496 NET-TELEMETRY: Frage anonyme Netzwerkstatistik
  src/launcher_gui_account.c
  src/launcher_gui_int.h
  src/launcher_u8.c
  src/launcher_cfg.c
  src/launcher_ctrl.c
  src/sb_launcher.manifest
  src/launcher_assist.c
  src/launcher_packtest.c
  src/launcher_rules.c
  src/launcher_update.c
  src/launcher_gbanana.c # W650 PACK-MGR: GameBanana-Client (Katalog, Download, sichere Installation)
  src/launcher_alpha.c
  src/launcher_alpha.h
  src/launcher_alpha.inc
  src/launcher_diag.c
  src/launcher_diag.h
  src/launcher_diag.inc
  src/launcher_games.c
  src/launcher_orig.c
  src/launcher_layout.c
  src/launcher_account.c
  src/launcher_camp.c
  src/launcher_acchelp.c # W537 LAUNCHER-SLIM: Konto-Auftraege ueber sb_account.exe
  src/launcher_netrep_q.c # W757 REPORT-FLUSH: Berichts-Warteschlange ueber den Konto-Dienst senden
  src/launcher_gui_perfrep.c # W768 PERF-REPORT: Frage/Schalter/Vorschau anonyme Leistungsberichte
  ../harness/src/sb_perfrep_core.c # W768: Zeile, Vorschau, Warteschlange
  src/launcher_intro.c # W639 LAUNCHER-POLISH2: Startanimation (~0,5 s, eigene GDI-Zeichnung)
  src/launcher_motion.c # W665 LAUNCHER-MOTION: Aus-/Einfahren der Unterpunkte, Seiten-/Spielwechsel
  src/launcher_xmas.c # W792 LAUNCHER-XMAS: Weihnachts-Skin 10.-24.12. (Lichterkette, Schnee, Gruss)
  src/launcher_intro_snd.c # W648 INTRO-PLUS: Startsound (zur Laufzeit synthetisiert, PlaySound aus dem Speicher)
  ../harness/src/input_sbc_usb.c
  ../harness/src/input_joy.c
  ../harness/src/input_despike.c
  ../harness/src/sbc_fixture.c
  ../harness/src/sbc_test.c
  ../harness/src/sb_lang.c
  ../harness/src/sb_packscan.c
  ../harness/src/sb_sha256.c
  ../harness/src/iso_vfs.c
  ../harness/src/sb_gamever.c
  ../harness/src/sb_userdata.c
  ../harness/src/sb_savecheck.c
  ../harness/src/sb_diagcore.c
  ../harness/src/sb_crashtel.c # W522 CRASH-TELEMETRY: Exitcode einordnen
  ../harness/src/sb_gpumem.c # W780 GPU-VRAM-32BIT: Grafikspeicher als 64-Bit-Wert (Diagnosepaket)
  ../harness/src/sb_compat.c # W713 PROTON-DIAG: Laufzeitumgebung (gemeinsam mit dem Client)
  ../harness/src/sb_mstone.c # W713 PROTON-DIAG: Start-Meilensteine (start_launcher.txt, Auswertung start_game.txt)
  src/launcher_start.c # W713 PROTON-DIAG: Startbeobachtung, Haenger beim Start, start_fail, Rueckfall beim naechsten Start
  src/launcher_gui_lxsetup.c # W755 LINUX-SETUP: Einrichtungsassistent Original-Controller unter Wine/Proton
  ../harness/src/music_lib.c # W601 BOOMBOX-OWN: Musikbibliothek (gemeinsam mit dem Client, keine Dekoder)
  src/hlog_stub.c
)
target_include_directories(sb_launcher PRIVATE src ../harness/src ${CMAKE_CURRENT_BINARY_DIR})
# W639 LAUNCHER-POLISH2: ausgelieferte Startdatei heisst Steelbound.exe (Nutzer 30.11.). Das CMake-Ziel bleibt
# sb_launcher (Build-Skripte, Abhaengigkeiten); Ausgabe, PDB, Map und VERSIONINFO (OriginalFilename) folgen dem Namen.
set_target_properties(sb_launcher PROPERTIES OUTPUT_NAME Steelbound)
# W142: Sprachdateien neben die Binaries legen (de.lang; en ist eingebaut)
add_custom_command(TARGET sb_launcher POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${SB_LANG_DIR}
    $<TARGET_FILE_DIR:sb_launcher>/lang)
# W535 AVVT: Hintergrundbild als Datei neben die Exe (statt RCDATA-Ressource)
add_custom_command(TARGET sb_launcher POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:sb_launcher>/res
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SB_BG_PNG}
    $<TARGET_FILE_DIR:sb_launcher>/res/launcher_bg.png
  # W543 AV-MOTW: CSS der Hilfeseiten als Datei neben der Exe (statt Textblock in der Exe)
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/res/help.css
    $<TARGET_FILE_DIR:sb_launcher>/res/help.css)
# W142: Sprach-Konsistenz bei jedem Build pruefen (Fehler = Build rot)
add_custom_target(lang_check ALL
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../harness/scripts/lang_check.py
    ${CMAKE_CURRENT_SOURCE_DIR}/..
  WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/..)
# Fallback-Suchpfad fuer den Client (Buildzeit); zur Laufzeit gewinnen:
# --client-dir, SB_HARNESS_DIR, Exe-Ordner (s. lcfg_find_client_dir).
if(SB_EDITION_COMMUNITY)
  target_compile_definitions(sb_launcher PRIVATE SB_EDITION_COMMUNITY=1)
  # W513 DEFENDER: Release-Launcher mit vollstaendiger PDB wie sb_emu (W279). Bisher fehlte
  # sb_launcher.pdb (keep_pdbs listet sie, Launcher-Abstuerze waren nicht aufloesbar) und die Exe hatte
  # keinen CodeView-Eintrag. /OPT:REF,ICF ausdruecklich, weil /DEBUG sonst NOREF/NOICF setzt (Code bleibt gleich).
  # W538 AVLINK: seit dem Schalter SB_RELEASE_DEBUGINFO (oben), Standard full = genau diese Optionen.
  sb_release_debuginfo(sb_launcher)
  if(SB_LOC_PLAY)
    target_compile_definitions(sb_launcher PRIVATE SB_LOC_PLAY=1)
  endif()
else()
  target_compile_definitions(sb_launcher PRIVATE
    SB_HARNESS_DIR_DEFAULT="${CMAKE_CURRENT_SOURCE_DIR}/../harness/build/Release")
  # W336 LOC-TESTPARTNER: nur interne Ausgabe (community.include nimmt die Datei heraus)
  target_sources(sb_launcher PRIVATE src/launcher_loctp.c src/launcher_loctp.h)
  target_compile_definitions(sb_launcher PRIVATE SB_HAVE_LOCTP=1)
  # 18.11.: steelnet v2 ist live (W335 abgenommen, Pins gesetzt) - Testpartner darf den echten Dienst nutzen
  target_compile_definitions(sb_launcher PRIVATE LOCTP_REAL_SERVICE_ON=1)
endif()
target_link_libraries(sb_launcher PRIVATE comdlg32 shell32 ole32 comctl32 setupapi winusb
  uxtheme dwmapi windowscodecs winhttp crypt32 bcrypt ws2_32 winmm) # bcrypt/ws2_32 nur noch fuer den Netzteil (Dev/Test); winmm: W648 Startsound (PlaySound)
# W250 UPDATE-CHECK: Release-Version wie beim Client (make_alpha.py setzt
# -DSB_VERSION=0.1.0-alpha.N fuer beide Komponenten); leer = Entwickler-Build,
# dann ist der Update-Hinweis ausgeblendet (nichts zu vergleichen).
set(SB_VERSION "" CACHE STRING "Release-Version (leer = Entwickler-Build)")
if(NOT SB_VERSION MATCHES "^[A-Za-z0-9.+-]*$")
  message(FATAL_ERROR "SB_VERSION nur aus A-Z a-z 0-9 . + - (ist: ${SB_VERSION})")
endif()
if(SB_VERSION)
  target_compile_definitions(sb_launcher PRIVATE "SB_VERSION_STR=\"${SB_VERSION}\"")
endif()
# W334 (SECURITY.md §9, L6): Test-Haken (z. B. --steelnet game-auth gibt den Spielschluessel aus) nur in
# Entwickler-Builds; Release-Builds (make_alpha setzt SB_VERSION) haben sie nicht.
if(NOT SB_VERSION)
  target_compile_definitions(sb_launcher PRIVATE SB_TEST_HOOKS=1)
endif()
# W532 AVFP: Selbsttest (--selftest, ~13 000 Zeilen mit Testvektoren: Attrappen-HTTP-Anfragen an den
# Discord-Ruecklauf, Passwort-JSON, Testschluessel, DPAPI-Proben) nicht im ausgelieferten Release-Launcher -
# fuer Virenscanner-Heuristiken sah das nach Backdoor/Token-Stealer aus. AUTO = nur in Entwickler-Builds
# (ohne SB_VERSION). make_alpha.py baut fuer den Erststart-Selbsttest zusaetzlich einen nicht ausgelieferten
# Test-Launcher mit -DSB_LAUNCHER_SELFTEST=ON (gleiche Quellen, gleiche SB_VERSION). Ohne Aufrufer entfernt
# der Linker (/OPT:REF, /Gy, /GF) Testcode und Teststrings.
set(SB_LAUNCHER_SELFTEST "AUTO" CACHE STRING "W532: Selbsttest einbauen (AUTO = nur ohne SB_VERSION | ON | OFF)")
set_property(CACHE SB_LAUNCHER_SELFTEST PROPERTY STRINGS AUTO ON OFF)
if(SB_LAUNCHER_SELFTEST STREQUAL "AUTO")
  if(SB_VERSION)
    set(SB_LAUNCHER_SELFTEST_ON 0)
  else()
    set(SB_LAUNCHER_SELFTEST_ON 1)
  endif()
elseif(SB_LAUNCHER_SELFTEST)
  set(SB_LAUNCHER_SELFTEST_ON 1)
else()
  set(SB_LAUNCHER_SELFTEST_ON 0)
endif()
target_compile_definitions(sb_launcher PRIVATE SB_LAUNCHER_SELFTEST=${SB_LAUNCHER_SELFTEST_ON})
# W535 AVVT: GUI-Selbsttest-Quellen nur im Test-/Entwickler-Launcher. /OPT:REF entfernt zwar deren Code, aber nicht
# die statischen Puffer (.bss ist kein COMDAT): ~2,5 MB der 5,7 MB grossen .data (VirtualSize) im Release-Launcher 0.6.3.
if(SB_LAUNCHER_SELFTEST_ON)
  target_sources(sb_launcher PRIVATE src/launcher_gui_test.c src/launcher_gui_test_loc.c
                 src/launcher_gui_test_insig.c # W554
                 src/launcher_gui_test_lpk.c # W556 LTX: LoC-Packs (Fall 74i)
                 src/launcher_gui_test_w629.c # W629 LAUNCHER-REVIEW (Fall 74o)
                 src/launcher_gui_test_w632.c # W632 LAUNCHER-POLISH (Fall 74p)
                 src/launcher_gui_test_w633.c # W633 ESC-SIMPLE (Fall 74q)
                 src/launcher_gui_test_w635.c # W635 LAUNCHER-CLEAN2 (Fall 74r)
                 src/launcher_gui_test_w639.c # W639 LAUNCHER-POLISH2 (Fall 74s)
                 src/launcher_gui_test_w641.c # W641 LAUNCHER-SPEED (Messung --state perf, Fall 74t)
                 src/launcher_gui_test_w646.c # W646 MONQ-CLEAR (Fall 74u)
                 src/launcher_gbanana_test.c
                 src/launcher_gui_test_w650.c # W650 PACK-MGR: Packs > Community (Fall 74w, Belege gb_*) # W650 PACK-MGR: GameBanana-Client ohne Netz (Fall 50a-50k)
                 src/launcher_gui_test_w648.c # W648 INTRO-PLUS (Fall 74v)
                 src/launcher_gui_test_w665.c # W665 LAUNCHER-MOTION (Fall 74z)
                 src/launcher_gui_test_w666.c # W666 SB-EXTRAS: Seite Extras (Fall 74x)
                 src/launcher_gui_test_w658.c # W658 LNET-LAYOUT: Netzwerk-Seite in Karten (Fall 74y)
                 src/launcher_gui_test_w729.c # W729 RB-OFF: Rollback voruebergehend aus (Fall 77i)
                 src/launcher_gui_test_w676.c # W676 MONQ-SHARP: Schalter Sharp monitor image (Fall 75a)
                 src/launcher_gui_test_w683.c # W683 GRAIN-CLOCK: Auswahl Grain timing (Fall 75f)
                 src/launcher_gui_test_w687.c # W687 NAV-GHOST: Seitenleiste pixelgleich mit Neuaufbau (Fall 75g)
                 src/launcher_gui_test_w748.c # W748 LINUX-SBC: Original-Controller unter Wine/Proton (Fall 75h)
                 src/launcher_gui_test_w757.c  # W757 REPORT-FLUSH: Berichte ueber den Konto-Dienst (Fall 77j)
                 src/launcher_gui_test_w768.c  # W768 PERF-REPORT: Leistungsberichte (Fall 77k)
                 src/launcher_gui_test_w755.c  # W755 LINUX-SETUP: Einrichtungsassistent (Fall 75i)
                 src/launcher_gui_test_w787.c  # W787 NOTIFY: Auswahl Notifications (Fall 75j)
                 src/launcher_gui_test_w789.c  # W789 CTRL-LIGHT-OVERLAY: Schalter Controller light overlay (Fall 75k)
                 src/launcher_gui_test_w792.c) # W792 LAUNCHER-XMAS: Zeitraum, Schalter, Ueberlagerung (Fall 75l)
endif()
# W537 LAUNCHER-SLIM: Netzteil des Kontos (HTTPS, Challenge-Response, Discord-Loopback, Lobbyliste, Erreichbarkeit,
# Kampagnen-Probe, DPAPI-Schreiben) nur noch im Hilfsprogramm sb_account.exe (unten) und - fuer --steelnet (Konto-CLI)
# und den Selbsttest - im Entwickler-/Test-Launcher (gleiche Bedingung wie LCLI_DEV_TOOLS in launcher.c). Der
# ausgelieferte Launcher hat damit kein ws2_32, kein bcrypt, keine Zertifikats-APIs und keinen Empfaenger mehr.
#
# W543 AV-MOTW: Microsoft Defender stufte sb_account.exe 0.6.4 beim Herunterladen als Trojaner ein (kleine fensterlose
# Exe mit Netz, DPAPI, Loopback-Empfaenger, vom Launcher alle paar Sekunden unsichtbar gestartet = typisches Stealer-
# Profil). Standard jetzt: SB_ACCOUNT_HELPER=OFF -> die Auftraege laufen im Launcher selbst (gleicher Code
# launcher_accjob.c, gleiche Haertung, kein Kindprozess, eine Exe weniger im Paket). ON = W537-Weg (sb_account.exe).
option(SB_ACCOUNT_HELPER "W537: Konto-Auftraege im Hilfsprogramm sb_account.exe statt im Launcher (W543: Standard OFF)" OFF)
if(SB_ACCOUNT_HELPER)
  target_compile_definitions(sb_launcher PRIVATE LACH_SPAWN=1)
endif()
if(NOT SB_VERSION OR SB_LAUNCHER_SELFTEST_ON)
  set(SB_LAUNCHER_NET_DEV 1)
  target_sources(sb_launcher PRIVATE src/launcher_account_net.c src/launcher_camp_net.c ../harness/src/sb_tls.c
    src/launcher_accjob.c)
elseif(NOT SB_ACCOUNT_HELPER)
  # W543: Release-Launcher ohne Hilfsprogramm - Netzteil wie im Hilfsprogramm (LACC_HELPER: ohne Konto-CLI, ohne
  # Selbsttest, ohne TLS-Probe/BearSSL; Browser nur ueber die geprueften URL des Launchers)
  set(SB_LAUNCHER_NET_DEV 0)
  target_sources(sb_launcher PRIVATE src/launcher_account_net.c src/launcher_camp_net.c src/launcher_accjob.c)
  set_source_files_properties(src/launcher_account_net.c src/launcher_camp_net.c PROPERTIES
    COMPILE_DEFINITIONS LACC_HELPER=1)
else()
  set(SB_LAUNCHER_NET_DEV 0)
endif()
message(STATUS "W537: Konto-Netzteil im Launcher (nur Entwickler/Test) = ${SB_LAUNCHER_NET_DEV}, W543 SB_ACCOUNT_HELPER=${SB_ACCOUNT_HELPER}")
# W543 AV-MOTW: Englisch aus lang/en.lang neben der Exe statt ~130 KB eingebautem Text (sb_lang.c)
target_compile_definitions(sb_launcher PRIVATE SB_LANG_EN_FILE=1)
# /Gw: auch statische Daten (z. B. Testtabellen in Funktionen) als COMDAT, damit /OPT:REF sie ohne Aufrufer entfernt.
target_compile_options(sb_launcher PRIVATE /Gw)
message(STATUS "SB_LAUNCHER_SELFTEST=${SB_LAUNCHER_SELFTEST} (${SB_LAUNCHER_SELFTEST_ON})")
message(STATUS "SB_VERSION=${SB_VERSION}")
# W421 LOC-VERSION-GATE: eigene steelnet-Version wie beim Client (W420, harness/CMakeLists.txt) aus poc-native/VERSION,
# auch in Entwickler-Builds; Vergleich mit min_client_version aus GET /v1/info (LoC-Start gesperrt, wenn aelter).
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/../VERSION SB_NET_VERSION LIMIT_COUNT 1)
string(STRIP "${SB_NET_VERSION}" SB_NET_VERSION)
if(NOT SB_NET_VERSION MATCHES "^[A-Za-z0-9.+-]+$")
  message(FATAL_ERROR "poc-native/VERSION ungueltig (${SB_NET_VERSION})")
endif()
target_compile_definitions(sb_launcher PRIVATE "SB_NET_VERSION=\"${SB_NET_VERSION}\"")
# REL-DEFENDER-FP: Dateieigenschaften (VERSIONINFO) wie beim Client, Version aus SB_VERSION bzw.
# poc-native/VERSION. Manifest (asInvoker, Win10/11, Per-Monitor-DPI v2, Common Controls v6) s.
# src/sb_launcher.manifest + Linker-UAC-Eintrag.
include(${CMAKE_CURRENT_SOURCE_DIR}/../harness/src/sb_verinfo.cmake)
sb_add_verinfo(sb_launcher "Steelbound Launcher")
# W585 ICONS: Programm-Icon (Amber-Fassung, res/sb_launcher.ico aus tools/icons/make_icons.py).
target_sources(sb_launcher PRIVATE res/sb_launcher_icon.rc)
target_compile_options(sb_launcher PRIVATE /W3)
# W217 FIRST-RUN: Launcher mit statischer CRT (/MT) - startet auch ohne
# VC++-Redistributable und meldet dann vor dem Spielstart klar, dass der
# Client (sb_emu.dll) sie braucht (app_client_runtime_missing).
set_property(TARGET sb_launcher PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Hybrid: nur vcruntime statisch, UCRT dynamisch (Teil von Windows 10/11).
target_link_options(sb_launcher PRIVATE "/NODEFAULTLIB:libucrt.lib" "ucrt.lib")
# W332 SEC-HARDEN: Binaer-Haertung (Nachweis: tools/sec/pe_harden_check.py, dumpbin).
#  /sdl       zusaetzliche Sicherheitswarnungen als Fehler + strengere /GS-Heuristik
#  /guard:cf  Control Flow Guard (indirekte Aufrufe nur auf gueltige Ziele)
#  /DYNAMICBASE /NXCOMPAT  ASLR + DEP (MSVC-Standard, hier ausdruecklich)
#  /DEPENDENTLOADFLAG:0x800  statische Importe (uxtheme, dwmapi, winhttp ...) nur aus
#             System32 - keine untergeschobenen DLLs aus dem Programmordner (z. B. Downloads).
#  /CETCOMPAT Schattenstapel-tauglich markiert (Windows erzwingt CET nur in 64-bit-Prozessen;
#             vorbereitet). /HIGHENTROPYVA gibt es nur fuer 64-bit (hier 32-bit).
target_compile_options(sb_launcher PRIVATE /sdl /guard:cf)
target_link_options(sb_launcher PRIVATE "/guard:cf" "/DYNAMICBASE" "/NXCOMPAT" "/DEPENDENTLOADFLAG:0x800" "/CETCOMPAT")

# ---------------------------------------------------------------------------------------------------------------------
# W537 LAUNCHER-SLIM: Konto-Hilfsprogramm sb_account.exe. Der Launcher startet es je Auftrag unsichtbar (vererbter
# unbenannter Speicherblock + Ereignisse, keine Pipes; launcher_acchelp.h): steelnet-Konto (HTTPS + SPKI-Pin, Challenge-Response), Discord-Anmeldung (lokaler Empfaenger
# 127.0.0.1 nur waehrend des Ablaufs), Lobbyliste, Erreichbarkeit (Kopf-Chip, Kampagne). Gleiche Quellen, Schalter,
# VERSIONINFO, Manifest und Haertung wie der Launcher; liegt im selben Ausgabeordner (neben Steelbound.exe).
if(SB_ACCOUNT_HELPER) # W543: nur noch auf Wunsch (Standard: Auftraege im Launcher)
add_executable(sb_account WIN32
  src/sb_account_main.c
  src/launcher_accjob.c
  src/launcher_account.c
  src/launcher_account_net.c
  src/launcher_camp.c
  src/launcher_camp_net.c
  src/launcher_u8.c
  src/launcher_netrep_q.c # W757
  ../harness/src/sb_crashtel.c # W757: crash-Zeile, Formpruefung
  ../harness/src/sb_perfrep_core.c # W768: Leistungsberichte (Warteschlange, Formpruefung)
  ../harness/src/sb_mstone.c
  ../harness/src/sb_sha256.c
  src/sb_account.manifest
)
target_include_directories(sb_account PRIVATE src ../harness/src ${CMAKE_CURRENT_BINARY_DIR})
target_compile_definitions(sb_account PRIVATE LACC_HELPER=1 "SB_NET_VERSION=\"${SB_NET_VERSION}\"")
if(SB_VERSION)
  target_compile_definitions(sb_account PRIVATE "SB_VERSION_STR=\"${SB_VERSION}\"")
else()
  target_compile_definitions(sb_account PRIVATE SB_TEST_HOOKS=1)
endif()
target_compile_definitions(sb_account PRIVATE SB_LAUNCHER_SELFTEST=${SB_LAUNCHER_SELFTEST_ON})
if(SB_EDITION_COMMUNITY)
  target_compile_definitions(sb_account PRIVATE SB_EDITION_COMMUNITY=1)
  sb_release_debuginfo(sb_account)  # W538 AVLINK (Standard full = /PDBALTPATH:%_PDB% /Zi /DEBUG:FULL /OPT:REF,ICF)
endif()
target_link_libraries(sb_account PRIVATE winhttp crypt32 bcrypt ws2_32)
sb_add_verinfo(sb_account "Steelbound Account Helper")
target_compile_options(sb_account PRIVATE /W3 /Gw /sdl /guard:cf)
set_property(TARGET sb_account PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_link_options(sb_account PRIVATE "/NODEFAULTLIB:libucrt.lib" "ucrt.lib"
  "/guard:cf" "/DYNAMICBASE" "/NXCOMPAT" "/DEPENDENTLOADFLAG:0x800" "/CETCOMPAT")
add_dependencies(sb_launcher sb_account)
endif() # SB_ACCOUNT_HELPER
