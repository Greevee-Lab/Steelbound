cmake_minimum_required(VERSION 3.24)
project(sb_harness C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "sb_harness braucht 32-bit: -A Win32")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ---- W116 EDITIONS: private (Standard, Hauptlinie) | community (Clean-Export) ----
# community: SB_EDITION_COMMUNITY=1 (keine privaten Standardpfade, s. src/sb_edition.h),
# PDB nur mit Dateinamen in den Binaries (/PDBALTPATH, keine Buildpfade). private:
# Kommandozeile unveraendert (kein Zusatz-Define), Verhalten bitgleich.
# Eigenes Build-Verzeichnis je Edition, z. B. -B poc-native/harness/build-community.
set(SB_EDITION "private" CACHE STRING "Edition: private | community")
set_property(CACHE SB_EDITION PROPERTY STRINGS private community)
if(SB_EDITION STREQUAL "community")
  set(SB_EDITION_COMMUNITY 1)
elseif(SB_EDITION STREQUAL "private")
  set(SB_EDITION_COMMUNITY 0)
  if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/sb_private_paths.h)
    message(FATAL_ERROR "SB_EDITION=private braucht src/sb_private_paths.h (nicht im Community-Export) - -DSB_EDITION=community verwenden")
  endif()
else()
  message(FATAL_ERROR "SB_EDITION muss private oder community sein (ist: ${SB_EDITION})")
endif()
message(STATUS "SB_EDITION=${SB_EDITION}")
# W353 LOC-DURCHSTICH / W389 RELEASE-030: LoC in der Community-Ausgabe (nur community wirksam). Seit 0.3.0
# Standard an (LoC fuer alle, Nutzerentscheid 20.11.); -DSB_LOC_PLAY=OFF = Notschalter (LoC-Start grau,
# Platzhalter-Transport). Client: LoC-Standards wie intern (W887: Lockstep-Haken immer, Rollback ausgebaut).
option(SB_LOC_PLAY "W389: LoC in der Community-Ausgabe (Standard an; OFF = LoC grau, Notschalter)" ON)
if(SB_LOC_PLAY AND NOT SB_EDITION_COMMUNITY)
  set(SB_LOC_PLAY OFF)  # intern ohne Wirkung, Kommandozeile bleibt unveraendert
endif()
message(STATUS "SB_LOC_PLAY=${SB_LOC_PLAY}")


# ---- Loader: winzig, kein CRT, fix auf 0x10000 (Vorbild: Cxbx cxbxr-ldr) ----
add_executable(sb_ldr src/ldr.c)
target_link_options(sb_ldr PRIVATE
  "/NODEFAULTLIB" "/DYNAMICBASE:NO" "/BASE:0x10000" "/FIXED"
  "/LARGEADDRESSAWARE" "/SUBSYSTEM:CONSOLE" "/ENTRY:rawMain")
target_link_libraries(sb_ldr PRIVATE kernel32)
target_compile_options(sb_ldr PRIVATE /W3 /GS-)
# W332 SEC-HARDEN: DEP ausdruecklich (das XBE-Abbild bekommt seine Seiten per VirtualProtect als
# PAGE_EXECUTE_READWRITE, xbe_loader.c/kernel_hle.c). Bewusst NICHT: /DYNAMICBASE (das XBE braucht
# die feste Basis 0x10000), /GS und /guard:cf (kein CRT -> kein Sicherheits-Cookie und keine
# Lade-Konfiguration; der Loader liest keine Fremddaten), /SAFESEH (SEH-Handler des Gastcodes liegen
# im Abbild-Bereich des Loaders). DLL-Suchpfad: SetDefaultDllDirectories in ldr.c.
target_link_options(sb_ldr PRIVATE "/NXCOMPAT")
# W455 UNICODE-PATHS: UTF-8 als aktive Codepage des ganzen Prozesses (Manifest gilt nur an der Exe).
# Damit sind alle A-APIs/CRT-Pfade in sb_emu.dll Unicode-fest (Benutzerprofil mit Kyrillisch usw.).
target_sources(sb_ldr PRIVATE src/sb_utf8.manifest)

# ---- W142 L10N-EN: eingebautes Englisch (sb_lang_en.inc aus en.lang) ----
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(SB_LANG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../lang)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SB_LANG_DIR}/en.lang)
execute_process(
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/lang_gen.py
    ${SB_LANG_DIR}/en.lang ${CMAKE_CURRENT_BINARY_DIR}/sb_lang_en.inc
  RESULT_VARIABLE SB_LANG_GEN_RC)
if(NOT SB_LANG_GEN_RC EQUAL 0)
  message(FATAL_ERROR "lang_gen.py scheiterte (en.lang pruefen)")
endif()

# ---- Emu-DLL: der eigentliche Harness ----
add_library(sb_emu SHARED
  src/sb_emu.def
  src/emu_main.c
  src/sb_relaunch.c
  src/hlog.c
  src/hcfg.c
  src/sb_lang.c
  src/xbe_loader.c
  src/guest_wx.c
  src/veh_oob.c
  src/kernel_hle.c
  src/krnl_sync.c
  src/krnl_file.c
  src/krnl_mem.c
  src/xdk_hooks.c
  src/hooks_d3d.c
  src/hooks_timing.c
  src/hooks_audio.c
  src/hooks_xapi.c
  src/hooks_input.c
  src/hooks_bots.c
  src/sb_rauto.c
  src/sb_rauto_core.c
  src/sb_mauto.c
  src/sb_mauto_core.c
  src/sb_quick.c
  src/sb_ally.c
  src/sb_cchain.c
  src/sb_cchain_core.c
  src/fs_emu.c
  src/sctrace.c
  src/d3d11_render.c
  src/sb_gpudiag.c # W707: letzte GPU-Arbeit fuer den Geraeteverlust-Bericht
  src/render_im.c
  src/render_dsc.c
  src/render_shader.c
  src/render_state.c
  src/render_rtt.c
  src/render_diag.c
  src/render_fx.c
  src/render_zft.c
  src/render_line.c
  src/render_mfx.c
  src/render_shfx.c
  src/render_monq.c
  src/render_fx_rem.c
  src/render_bloom.c
  src/render_aa.c
  src/render_d3ddbg.c
  src/sb_texhealth.c
  src/render_visq.c
  src/render_interp.c
  src/render_interp_rec.c
  src/render_vabudget.c # W746 INTEL-VA
  src/render_interp_match.c
  src/render_interp_shadow.c
  src/render_interp_replay.c
  src/render_interp_present.c
  src/render_interp_diag.c
  src/render_interp_photo.c
  src/render_interp_loc.c
  src/render_interp_proj.c # W762 PROJ-INTERP: Geschoss-Draws ueber die Geschossliste des Spiels
  src/render_interp_audit.c
  src/render_interp_cam.c
  src/render_warm.c
  src/render_locmenu.c
  src/render_edge.c
  src/render_cpersp.c
  src/render_monview.c
  src/render_cpanini.c
  src/render_xfx.c
  src/render_retro.c # W666 SB-EXTRAS: PS2-/Game-Boy-Look
  src/render_post.c
  src/render_winmode.c
  src/render_combiner.c
  src/render_shade.c
  src/render_vsh.c
  src/render_vshgen.c
  src/render_psgen.c
  src/sb_tex.c
  src/sb_remaster.c
  src/sb_packscan.c
  src/sb_sha256.c
  src/iso_vfs.c
  src/sb_discwait.c
  src/sb_profile.c
  src/sb_gamever.c
  src/loc_boot.c
  src/loc_ray.c # W724 LOC-GUARDPAGE: Kollisionsstrahl 0x94B90 (Ignorier-Index ausserhalb der Objekttabelle)
  src/loc_vis.c # W740 LOC-RASTER-GUARD: Leser der Sichtkarte (Zelle ausserhalb der 256x256-Tabelle)
  src/loc_gnd.c # W854 ISSUE-252: Ponton-Wirkung 0x14640 (Bodenpolygon-Index ausserhalb der Objekttabelle)
  src/loc_wsel.c # W752 LOC-CRASH-67C55: Waffenwahl der Ausruestung (Suche ohne Grenze ueber den Stapel)
  src/loc_wpreset.c # W873 LOADOUT-DEFAULTS (#263, Prototyp): Standard-Waffensaetze TYPE A/B/C neuer Piloten
  src/loc_mem.c
  src/loc_render.c
  src/loc_pad.c
  src/loc_aim.c
  src/loc_vpf.c
  src/loc_dodge.c
  src/loc_autogear.c
  src/loc_toggle.c
  src/loc_aimassist.c
  src/loc_smooth.c
  src/loc_proj.c # W762 PROJ-INTERP: Geschossliste je Tick fuer die Darstellung
  src/loc_audio.c
  src/loc_audio_scope.c
  src/loc_wma.c
  src/music_lib.c # W601 BOOMBOX-OWN: Bibliothek (auch Launcher)
  src/music_dec.c # W601: WAV eigen, MP3/FLAC/WMA ueber Media Foundation (dynamisch)
  src/music_vorbis.c # W601: eigener Ogg-Vorbis-Dekoder (Vorbis I)
  src/music_box.c # W601: SB-Kassetten / LoC-ST.DB
  src/loc_xact_fmt.c
  src/loc_sync.c
  src/loc_state.c
  src/loc_lshook.c # W887: Lockstep-Haken (Feld-Warten, Entnahme, eigener Rahmen, Regelung)
  src/loc_lampdiag.c
  src/loc_raindiag.c
  src/loc_rule.c
  src/loc_botroster.c # W668 BOT-NEXT: Bot-Liste des Hosts
  src/loc_botload.c # W705 BOT-VTPICK: VT-Tabelle und Waffen-Presets der Bots
  src/loc_botui.c # W668 BOT-NEXT: Bot-Overlay (Modell)
  src/loc_rulenet.c
  src/loc_chat.c
  src/loc_chatnet.c
  src/loc_lobbylist.c
  src/loc_hostmig.c
  src/loc_commteam.c # W760 (#239): COMM/Live-Cam nur im eigenen Team
  src/loc_solo.c # W555 SOLO-MODE (#144)
  src/loc_bot.c # W662 BOT-SOLO: Bots in LoC (loc_bots), KI aus src/bot
  src/loc_botlobby.c # W710 BOT-LOBBYLIST: Bots in der Lobby-Spielerliste
  src/loc_items.c # W924 CAMP-ITEM-DROPS: Item-Drops der Kampagne (Protokoll, Test-Drop)
  src/loc_trade.c # W935 CAMP-TRADE-REJECT: abgelehnter Handel ohne Sitzungsende
  src/bot/bot_math.c
  src/bot/bot_caps.c
  src/bot/bot_sense.c
  src/bot/bot_nav.c
  src/bot/bot_fine.c
  src/bot/bot_tactic.c
  src/bot/bot_team.c
  src/bot/bot_ctc.c # W890 BOT-CTC (#264): Capture the Container mit Rollen
  src/bot/bot_cq.c # W893 BOT-CQ-BASES: Conquest - Einnehmer, Begleiter, Verteidiger
  src/bot/bot_manip.c # W890 BOT-CTC-GRAB: Manipulator (Greifen)
  src/bot/bot_threat.c
  src/bot/bot_fire.c
  src/bot/bot_ammo.c
  src/bot/bot_evade.c
  src/bot/bot_melee.c # W805 BOT-GAPS: Nahkampfmodell
  src/bot/bot_position.c # W807 BOT-POSITION: Stellung im Gefecht
  src/bot/bot_range.c # W810 BOT-RANGE: Kampfentfernung nach Waffe
  src/bot/bot_pilot.c
  src/bot/bot_core.c
  src/bot/bot_comm.c # W731 BOT-COMMS
  src/bot/bot_wsel.c # W815 BOT-WEAPON: Waffenwahl nach gemessener Trefferchance
  src/loc_netpanel.c
  src/loc_netwarn.c # W726 NET-INDICATOR
  src/loc_netwarn_rule.c
  src/notify.c # W787 NOTIFY (#226): Benachrichtigungen beider Spiele (Anbindung, Zeichnung)
  src/notify_core.c # W787: reiner Kern (Warteschlange, Platzwahl)
  src/ctrl_light.c # W789 CTRL-LIGHT-OVERLAY (#244): Controller-Lampe + belegte Taste (Anbindung, Zeichnung)
  src/ctrl_light_core.c # W789: reiner Kern (Lampentabelle, Filter, Vorrang, Entprellen, Tastentext, Platz)
  src/loc_natclass.c # W751 PUNCH-DIAG: NAT-Klasse (rein, auch fuer die Anzeige W753)
  src/loc_replayctl.c
  src/sb_rcam.c # W882 REPLAY-KAMERA
  src/render_dof.c # W882 Tiefenschaerfe
  src/loc_lobbywidget.c
  src/loc_menuinfo.c # W541 MENU-WIDGET: Kampagnenkarte (Feldbesitz, Frontlinie)
  src/loc_json.c # W907: Mini-JSON-Leser (rein; Transport + lmi_parse, auch im Notschalter-Bau)
  src/loc_menuwidget.c # W541: Zeichnung der Hauptmenue-Uebersicht
  src/loc_lsarb.c
  src/loc_lsarb_game.c
  src/krnl_loc.c
  src/sb_userdata.c
  src/sb_savecheck.c
  src/sb_overlay.c
  src/overlay_style.c
  src/overlay_theme.c # W564 OVERLAY-SKIN: Skin-Tabellen
  src/ovs_gamefont.c # W564: Spielschriften zur Laufzeit
  src/ovs_ttf.c # W564: XFONT-Bitmap -> TrueType
  src/ovs_gameart.c # W612 SKIN-AUTHENTIC: Container/Texturen/Zeichensatz/WAV der Disc
  src/overlay_authentic.c # W612: Stil "Original game" (Zeichenweg, Bausteine, Menuetoene)
  src/sb_pause.c
  src/render_photo.c
  src/sb_grain_gif.c # W756 GRAIN-GIF: Korn-GIF (Aufnahme)
  src/sb_gif.c # W756: GIF-Encoder (rein)
  src/render_clip.c
  src/render_vexp.c
  src/vexp_enc.c
  src/sb_feedback.c
  src/sb_diagcore.c
  src/sb_crash.c
  src/sb_crashtel.c # W522 CRASH-TELEMETRY: Absturzklasse fuer den Netzbericht
  src/sb_perfrep_core.c # W768 PERF-REPORT: Kern des Leistungsberichts (Statistik, Zeile, Warteschlange)
  src/sb_perfrep.c # W768 PERF-REPORT: Sammler im Spiel (nur mit Zustimmung)
  src/loc_slowpc_core.c # W859 SLOW-PC (#259): Kern der Langsamer-PC-Erkennung
  src/loc_slowpc.c # W859 SLOW-PC: Erkennung im Netzspiel, Banner, Datei fuer den Launcher
  src/sb_gpumem.c # W780 GPU-VRAM-32BIT: Grafikspeicher als 64-Bit-Wert (D3DKMT, auch im 32-Bit-Prozess)
  src/sb_compat.c # W713 PROTON-DIAG: Laufzeitumgebung (Windows/Wine/Proton, DXVK, Grafiktreiber-Familie)
  src/sb_mstone.c # W713 PROTON-DIAG: Start-Meilensteine (start_game.txt)
  src/sb_perfhud.c
  src/sb_nethud.c
  src/sb_watermark.c
  src/sb_origview.c
  src/sb_stage.c # W579 SB-ATMOS: Stage-Daten-Override + stage_ab
  src/sb_view.c # W595 VIEW-DIST: Sichtweite/Nebel/Sonne als Experimental-Regler
  src/sb_viewmap.c # W614 VIEW-150: Kartenversatz der Sicht-Zellenkarte (Sichtweite > 130 %)
  src/audio_out.c
  src/audio_fmt.c
  src/audio_mix.c
  src/audio_ring.c
  src/audio_lat.c # W630 AUDIO-ALTTAB: Fuellstand-Regelung der Live-Ausgabe
  src/audio_3d.c
  src/audio_fx.c
  src/audio_spatial.c
  src/diag_states.c
  src/diag_campaign.c
  src/diag_input.c
  src/watch_dr.c
  src/input_sbc_usb.c
  src/sbc_fixture.c
  src/sbc_wire.c
  src/input_despike.c
  src/input_map.c
  src/input_joy.c
  src/input_mouse.c
  src/sb_state.c
  src/input_tap.c
  src/hlock.c
  src/vr.c
)
target_include_directories(sb_emu PRIVATE src ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(sb_emu PRIVATE d3d11 dxgi dxguid dbghelp windowscodecs ole32 oleaut32 uuid winmm setupapi winusb synchronization mfuuid) # W367: mfuuid = nur GUIDs (statisch); mfplat/mfreadwrite dynamisch
# W286 LOC-SYSLINK / W292 LOC-COMM: Netz-HLE (Winsock, nur Loopback/private LAN-Adressen, kein Bind auf
# alle Schnittstellen, kein DNS, nur mit loc_boot=1) in beiden Fassungen (Nutzer 15.11.: "keine Geheimnisse").
# Community: clean_check-Freigaben in editions/clean_allow.tsv (Kategorie netz); der LoC-Start im Launcher
# bleibt dort gesperrt (lgame_loc_client_ready).
target_sources(sb_emu PRIVATE src/loc_net.c src/loc_net_core.c src/loc_netsim.c src/loc_route.c src/loc_live.c src/loc_live_hle.c src/loc_camp.c src/loc_camp_bridge.c src/loc_campext.c src/loc_campbots.c src/loc_netpilots.c) # W824: loc_campext (rein, Erweiterungskanal), loc_campbots (K31 Bot-Plan in der Lobby); W395: loc_route (Wegwahl); W479: loc_live (Xbox-Live-Modus); W788: loc_netpilots (rein, Netz-Uebersicht je Pilot)
# W324 LOC-NETPLAY: eigener UDP-Transport mit Internet-Treffpunkt (DNS, Relays). W389: seit 0.3.0 auch im
# Community-Export; nur mit -DSB_LOC_PLAY=OFF bekommt Community den Platzhalter (Original-Transport).
# W464 NET-CORE: Transport in Module aufgeteilt (gemeinsamer Zustand loc_tun_int.h, Modulkarte BERICHT_M2 W464).
# W899 FUZZ-BUILD: Modullisten (SB_LOC_TUN_FULL, SB_LOC_SEC_SRC, SB_BEARSSL_SRC, SB_LOC_NET_DEPS) in
# src/loc_net_sources.cmake - gemeinsam mit dem Fuzz-Projekt tests/fuzz/proj_net (neue Module kommen dort mit).
include(${CMAKE_CURRENT_SOURCE_DIR}/src/loc_net_sources.cmake)
if(SB_EDITION_COMMUNITY AND SB_LOC_PLAY)
  if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/loc_tun.c)
    message(FATAL_ERROR "SB_LOC_PLAY=ON braucht src/loc_tun.c (Community-Export ab W389 bzw. 0.3.0)")
  endif()
  set(SB_LOC_TUN_SRC ${SB_LOC_TUN_FULL})
elseif(SB_EDITION_COMMUNITY)
  set(SB_LOC_TUN_SRC src/loc_tun_stub.c)
else()
  set(SB_LOC_TUN_SRC ${SB_LOC_TUN_FULL})
endif()
target_sources(sb_emu PRIVATE ${SB_LOC_TUN_SRC})
target_link_libraries(sb_emu PRIVATE ws2_32)
# W334 LOC-SEC-CLIENT: Sicherheitsprotokoll v2 (SECURITY.md §12 B) - SChannel-TLS mit SPKI-Pin, SBT2 ueber CNG,
# Gastfilter (auch in den HLE-Hooks beider Fassungen). Netznahe neue Dateien mit /sdl /W4 /WX (SECURITY.md §7).
set_source_files_properties(${SB_LOC_SEC_SRC} PROPERTIES COMPILE_OPTIONS "/sdl;/W4;/WX")
# W407 CRYPTO-PORTABLE: X25519 und AES-256-GCM aus einer unveraenderten Teilkopie von BearSSL 0.6 (MIT,
# third_party/bearssl/LICENSE.txt) statt Windows-CNG - gleiche Bausteine auf jeder Plattform, zeitkonstant
# (aes_ct, ghash_ctmul, c25519_m31). Protokoll unveraendert (SECURITY.md §4), Selbsttest + Vektoren pruefen es.
add_library(sb_bearssl STATIC ${SB_BEARSSL_SRC}) # Liste: src/loc_net_sources.cmake (W899)
target_include_directories(sb_bearssl PUBLIC third_party/bearssl/inc PRIVATE third_party/bearssl/src)
target_compile_options(sb_bearssl PRIVATE /W3 /sdl /wd4267) # C4267 nur aus dem (ungenutzten) bearssl_ssl.h
target_sources(sb_emu PRIVATE ${SB_LOC_SEC_SRC})
target_link_libraries(sb_emu PRIVATE sb_bearssl bcrypt secur32 crypt32)
# W538 AVLINK: Debug-Infos von sb_emu.dll in der community-Ausgabe (wie im Launcher, s. dort):
#   full (Standard) = /Zi /DEBUG:FULL, CodeView-Name per /PDBALTPATH:%_PDB% (unten, W116); noref = wie full
#   (sb_emu hatte nie /OPT:REF,ICF); off = ohne /Zi und /DEBUG, nur /MAP; name = CodeView-Name woertlich sb_emu.pdb
set(SB_RELEASE_DEBUGINFO "full" CACHE STRING "W538: Debug-Infos der Release-Binaries: full | off | name | noref")
set_property(CACHE SB_RELEASE_DEBUGINFO PROPERTY STRINGS full off name noref)
if(NOT SB_RELEASE_DEBUGINFO MATCHES "^(full|off|name|noref)$")
  message(FATAL_ERROR "SB_RELEASE_DEBUGINFO muss full, off, name oder noref sein (ist: ${SB_RELEASE_DEBUGINFO})")
endif()
set(SB_EMU_DEBUGINFO_OFF 0)
if(SB_EDITION STREQUAL "community" AND SB_RELEASE_DEBUGINFO STREQUAL "off")
  set(SB_EMU_DEBUGINFO_OFF 1)
endif()
if(NOT SB_EMU_DEBUGINFO_OFF)
  target_compile_options(sb_emu PRIVATE /Zi)
endif()
# W279 DIAG-CRASH: Release (community) mit vollstaendiger PDB - FASTLINK-PDBs
# verweisen auf die .obj-Dateien und taugen spaeter nicht zum Aufloesen von
# Minidumps (crash_symbolize.py). Private Builds bleiben schnell (FASTLINK),
# ausser -DSB_PDB_FULL=ON.
option(SB_PDB_FULL "Vollstaendige PDB (/DEBUG:FULL) statt FASTLINK" OFF)
if(SB_EMU_DEBUGINFO_OFF)
  # W538: kein /DEBUG (die Map-Datei kommt von /MAP unten)
elseif(SB_EDITION STREQUAL "community" OR SB_PDB_FULL)
  target_link_options(sb_emu PRIVATE /DEBUG:FULL)
else()
  target_link_options(sb_emu PRIVATE /DEBUG:FASTLINK)
endif()
target_link_options(sb_emu PRIVATE "/BASE:0x30000000" "/DYNAMICBASE:NO" "/STACK:8388608" "/MAP")
# W332 SEC-HARDEN: /sdl (Sicherheitswarnungen als Fehler, strengere /GS-Heuristik; /GS ist
# MSVC-Standard), DEP ausdruecklich, statische Importe nur aus System32 (zusaetzlich zu
# SetDefaultDllDirectories in ldr.c). Bewusst NICHT: /DYNAMICBASE (feste Basis 0x30000000:
# VEH-OWN-Bereich, Speicher-Layout/Golden deterministisch) und /guard:cf (CFG wirkt nur, wenn die
# Exe es hat; sb_ldr.exe kann es nicht, s. dort). Begruendung: BERICHT_M2 Abschnitt W332.
target_compile_options(sb_emu PRIVATE /sdl)
target_link_options(sb_emu PRIVATE "/NXCOMPAT" "/DEPENDENTLOADFLAG:0x800")
target_compile_options(sb_emu PRIVATE /W3)

# ---- sbc_probe: USB-Testprogramm zum Original-Controller (W49, CTRL-SBC) ----
# Eigene Exe, nutzt nur input_sbc_usb.* (kein Harness-Code). sb_emu bleibt
# unveraendert (Verdrahtung folgt in Welle 4, W44).
add_executable(sbc_probe
  src/sbc_probe.c
  src/sbc_fixture.c
  src/sbc_test.c
  src/input_sbc_usb.c
)
target_include_directories(sbc_probe PRIVATE src)
target_link_libraries(sbc_probe PRIVATE setupapi winusb)
target_compile_options(sbc_probe PRIVATE /W3)

# ---- rcam_selftest: W882 freie Replay-Kamera (Mathematik, Daempfung, Grenzen, Tiefenschaerfe-Formeln) ----
add_executable(rcam_selftest src/rcam_selftest.c)
target_include_directories(rcam_selftest PRIVATE src)
target_compile_options(rcam_selftest PRIVATE /W3)

# ---- input_selftest: Vergleich alt<->neu + Gamepad-Logik (W76) ----
add_executable(input_selftest
  src/input_selftest.c
  src/input_mouse_selftest.c
  src/sb_rauto_core.c
  src/sb_mauto_core.c
  src/sb_cchain_core.c
  src/audio_vol.c
  src/sb_profile.c
  src/input_map.c
  src/input_joy.c
  src/input_despike.c
  src/input_tap.c
  src/input_sbc_usb.c
  src/sbc_fixture.c # W558: Aussetzer-Fixture (Block W558)
)
target_include_directories(input_selftest PRIVATE src)
target_link_libraries(input_selftest PRIVATE setupapi winusb)
target_compile_options(input_selftest PRIVATE /W3)

# ---- sbc_bridge_selftest: Paketformat der Linux/Wine-Controller-Bridge (W706 SBC-BRIDGE, ohne Netz/Geraet) ----
add_executable(sbc_bridge_selftest
  src/sbc_bridge_selftest.c
  src/input_sbc_usb.c
)
target_include_directories(sbc_bridge_selftest PRIVATE src)
target_link_libraries(sbc_bridge_selftest PRIVATE setupapi winusb ws2_32) # W748: ws2_32 nur fuer den Fake-Helfer im Test
target_compile_options(sbc_bridge_selftest PRIVATE /W3) # /W4 sauber bis auf alten C4132 in input_sbc_usb.c

# ---- veh_oob_selftest: Lesebefehl mit Speicherwert 0 im unbelegbaren Granule-Rest (W763 OOB-READ, GitHub #186) ----
add_executable(veh_oob_selftest
  tests/veh_oob_selftest.c
  src/veh_oob.c
)
target_include_directories(veh_oob_selftest PRIVATE src)
target_compile_options(veh_oob_selftest PRIVATE /W4 /WX)

# ---- loc_mw_selftest: W776 Kopfzeile Saison/Runde im Kampagnenfeld des LoC-Menue-Widgets (Schriftmasse, EN/DE, alle Stile) ----
add_executable(loc_mw_selftest
  tests/loc_mw_selftest.c
  src/overlay_style.c
  src/overlay_authentic.c
  src/overlay_theme.c
  src/ovs_gameart.c
  src/loc_menuinfo.c
  src/loc_json.c # W907: lmi_parse liest mit js_*
  src/sb_sha256.c # W885: Pruefsumme der Vergabe-Tabellen (lmi_tabs_set)
)
target_include_directories(loc_mw_selftest PRIVATE src)
target_link_libraries(loc_mw_selftest PRIVATE gdi32 d3d11)
target_compile_options(loc_mw_selftest PRIVATE /W3)

# ---- hlock_selftest: Suspend-Fenster der Host-Sperren (W119 LOADLOCK) ----
add_executable(hlock_selftest
  src/hlock_selftest.c
  src/hlock.c
)
target_include_directories(hlock_selftest PRIVATE src)
target_link_libraries(hlock_selftest PRIVATE synchronization)
target_compile_options(hlock_selftest PRIVATE /W3)

# ---- loc_mem_selftest: LOCMEM-Allokator (Release, Quarantaene, Groessenklassen), synthetisch (W493 LOC-MEMLEAK) ----
add_executable(loc_mem_selftest
  tests/loc_mem_selftest.c
  src/loc_mem.c
  src/hlock.c
)
target_include_directories(loc_mem_selftest PRIVATE src)
target_link_libraries(loc_mem_selftest PRIVATE synchronization)
target_compile_options(loc_mem_selftest PRIVATE /W4 /WX)
target_link_options(loc_mem_selftest PRIVATE "/LARGEADDRESSAWARE") # W713: echte Platzsuche mit Spiegeln ueber 2 GB (wie sb_ldr)

# ---- iso_vfs_check: XDVDFS-Abbild pruefen/vergleichen (W150 ISO-DIRECT) ----
add_executable(iso_vfs_check
  tests/iso_vfs_check.c
  src/iso_vfs.c
  src/sb_discwait.c
  src/sb_gamever.c
  src/sb_sha256.c
  src/sb_userdata.c
  src/sb_savecheck.c
)
target_sources(iso_vfs_check PRIVATE src/sb_utf8.manifest) # W455: Pfade UTF-8 wie sb_ldr
target_include_directories(iso_vfs_check PRIVATE src)
target_compile_options(iso_vfs_check PRIVATE /W3)

# ---- vr_mock_runtime: OpenXR-Test-Runtime (W134 VR-PROTO, nur Tests) ----
# Eigene DLL + Manifest vr_mock_runtime.json neben den Binaries; Auswahl im
# Client per vr_runtime_json=<pfad>. Nie fuer Spieler (Launcher nutzt die
# aktive Runtime des Systems).
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/vr_mock_runtime.c)
add_library(vr_mock_runtime SHARED tests/vr_mock_runtime.c)
target_include_directories(vr_mock_runtime PRIVATE src)
target_link_libraries(vr_mock_runtime PRIVATE d3d11 dxgi dxguid)
target_compile_options(vr_mock_runtime PRIVATE /W3)
add_custom_command(TARGET vr_mock_runtime POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/vr_mock_runtime.json
    $<TARGET_FILE_DIR:vr_mock_runtime>/vr_mock_runtime.json)
endif()

# ---- loc_net_selftest: System-Link-Netz-HLE LoC, zwei Instanzen ueber Loopback (W286; seit W292 beide Fassungen) ----
add_executable(loc_net_selftest
  tests/loc_net_selftest.c
  src/loc_net_core.c
  src/loc_netsim.c
  ${SB_LOC_NET_DEPS} # W899: reine Module, s. src/loc_net_sources.cmake
  ${SB_LOC_TUN_SRC}
  ${SB_LOC_SEC_SRC}
)
target_include_directories(loc_net_selftest PRIVATE src)
# W879: Community-Tabelle aus dem Repo (Fall w879_table_tests)
target_compile_definitions(loc_net_selftest PRIVATE SB_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../data")
target_link_libraries(loc_net_selftest PRIVATE sb_bearssl ws2_32 winmm bcrypt secur32 crypt32)
target_compile_options(loc_net_selftest PRIVATE /W3)

# ---- loc_trade_selftest: W935 CAMP-TRADE-REJECT Entscheidung (abgelehnter Handel ohne Sitzungsende) ----
add_executable(loc_trade_selftest tests/loc_trade_selftest.c)
target_include_directories(loc_trade_selftest PRIVATE src)
target_compile_options(loc_trade_selftest PRIVATE /W4 /WX)

# ---- loc_live_selftest: W479 LIVE-LOGON Kern (Logon-/Task-Rueckgaben, Dienststatus, Gamertag-Regel, Pseudo-XUID, Merkdatei) ----
add_executable(loc_live_selftest
  tests/loc_live_selftest.c
  src/loc_live.c
  src/loc_camp.c
)
target_include_directories(loc_live_selftest PRIVATE src)
target_compile_options(loc_live_selftest PRIVATE /W4 /WX)

# ---- loc_chat_selftest: W437 LOC-CHAT Kern (Codec, Bereinigung, Ratenbremse, Stummschalten, Fuzz, Minidump-Loeschen) ----
add_executable(loc_chat_selftest
  tests/loc_chat_selftest.c
  src/loc_chat.c
)
target_include_directories(loc_chat_selftest PRIVATE src)
target_link_libraries(loc_chat_selftest PRIVATE dbghelp)
target_compile_options(loc_chat_selftest PRIVATE /W3)
set_source_files_properties(src/loc_chat.c PROPERTIES COMPILE_OPTIONS "/sdl;/W4;/WX") # netznah (SECURITY.md §7)

# ---- loc_audio_selftest: XACT-1-Parser (XWB/XSB) + Wave-Bank-Dekodierung, synthetische Daten (W298) ----
add_executable(loc_audio_selftest
  tests/loc_audio_selftest.c
  src/loc_xact_fmt.c
  src/loc_audio_scope.c
  src/audio_fmt.c
  src/loc_wma.c
)
target_include_directories(loc_audio_selftest PRIVATE src)
target_compile_definitions(loc_audio_selftest PRIVATE LW_SELFTEST=1) # W367: Playlist + Media-Foundation-Dekoder ohne Mischer
target_link_libraries(loc_audio_selftest PRIVATE mfuuid ole32)
target_compile_options(loc_audio_selftest PRIVATE /W3)

# ---- music_box_selftest: W601 BOOMBOX-OWN Bibliothek, ST.DB (Nachbildung der XAPI-Lesefunktionen), Dekoder, SB-Kassette ----
add_executable(music_box_selftest
  tests/music_box_selftest.c
  src/music_lib.c
  src/music_dec.c
  src/music_vorbis.c
  src/music_box.c
)
target_include_directories(music_box_selftest PRIVATE src)
target_compile_definitions(music_box_selftest PRIVATE MB_SELFTEST=1)
target_link_libraries(music_box_selftest PRIVATE mfuuid ole32)
target_compile_options(music_box_selftest PRIVATE /W4 /WX)

# ---- audio_reverb_selftest: W348 I3DL2-Hall (Nachhallzeit, Pegel, Stabilitaet, Kosten) + Huellkurven ----
add_executable(audio_reverb_selftest
  tests/audio_reverb_selftest.c
  src/audio_fx.c
  src/audio_spatial.c
  src/audio_3d.c
)
target_include_directories(audio_reverb_selftest PRIVATE src)
target_compile_definitions(audio_reverb_selftest PRIVATE AUFX_SELFTEST)
target_compile_options(audio_reverb_selftest PRIVATE /W3)

# ---- audio_ring_selftest: Unterlauf/Cursor-Reset der Bink-Ringstimmen, synthetischer Ring (ISSUE-10) ----
add_executable(audio_ring_selftest
  tests/audio_ring_selftest.c
  src/audio_ring.c
  src/audio_fmt.c
)
target_include_directories(audio_ring_selftest PRIVATE src)
target_compile_options(audio_ring_selftest PRIVATE /W3)

# ---- audio_lat_selftest: Fuellstand-Regelung der Live-Ausgabe (Drift, Ruecksetzen nach Aufholschwall), synthetisch (W630, #174) ----
add_executable(audio_lat_selftest
  tests/audio_lat_selftest.c
  src/audio_lat.c
)
target_include_directories(audio_lat_selftest PRIVATE src)
target_compile_options(audio_lat_selftest PRIVATE /W4 /WX)

# ---- loc_lsarb_selftest: Pufferregler des Lockstep (Einheiten + 2-Client-Modell); W887: bis dahin Teil von loc_rbi_selftest ----
add_executable(loc_lsarb_selftest
  tests/loc_lsarb_selftest.c
  tests/loc_lsarb_cases.c
  src/loc_lsarb.c
)
target_include_directories(loc_lsarb_selftest PRIVATE src)
target_compile_options(loc_lsarb_selftest PRIVATE /W3)

# ---- bot_selftest: eigene Bot-KI fuer LoC als reines Modul (src/bot), Ersatzwelt synthetisch (W661) ----
add_executable(bot_selftest
  tests/bot_selftest.c
  tests/bot_sim.c
  src/bot/bot_math.c
  src/bot/bot_caps.c
  src/bot/bot_sense.c
  src/bot/bot_nav.c
  src/bot/bot_fine.c
  src/bot/bot_tactic.c
  src/bot/bot_team.c
  src/bot/bot_ctc.c # W890 BOT-CTC (#264): Capture the Container mit Rollen
  src/bot/bot_cq.c # W893 BOT-CQ-BASES: Conquest - Einnehmer, Begleiter, Verteidiger
  src/bot/bot_manip.c # W890 BOT-CTC-GRAB: Manipulator (Greifen)
  src/bot/bot_threat.c
  src/bot/bot_fire.c
  src/bot/bot_ammo.c
  src/bot/bot_evade.c
  src/bot/bot_melee.c # W805 BOT-GAPS: Nahkampfmodell
  src/bot/bot_position.c # W807 BOT-POSITION: Stellung im Gefecht
  src/bot/bot_range.c # W810 BOT-RANGE: Kampfentfernung nach Waffe
  src/bot/bot_pilot.c
  src/bot/bot_core.c
  src/bot/bot_comm.c # W731 BOT-COMMS
  src/bot/bot_wsel.c # W815 BOT-WEAPON: Waffenwahl nach gemessener Trefferchance
  src/loc_botroster.c
  src/loc_botload.c # W705
  src/notify_core.c # W802 BOT-NOTIFY: Anzeige-Kern fuer S67 (Ersetzen, Stufen)
)
target_include_directories(bot_selftest PRIVATE src tests)
target_compile_options(bot_selftest PRIVATE /W3)

# ---- render_selftest: VSH-Interpreter/-Uebersetzung + Combiner (W77 RENDER-QA) ----
# W152 COMM-SELFTEST: privat mit render_selftest_data.h (Spiel-Testvektoren),
# community ohne (Vektoren zur Laufzeit aus der eigenen default.xbe) -> beide.
add_executable(render_selftest
  src/render_selftest.c
  src/ovs_ttf.c # W564: TrueType-Bau (synthetisch)
  src/ovs_gameart.c # W612: Bausteine der Disc (synthetisch)
  src/render_vsh.c
  src/render_vshgen.c
  src/render_psgen.c
  src/sb_gpudiag.c # W707
  src/render_vabudget.c # W746
  src/sb_gif.c # W756 GRAIN-GIF: Encoder (Fall GGIF756)
)
target_include_directories(render_selftest PRIVATE src)
target_link_libraries(render_selftest PRIVATE d3d11 gdi32 ole32 windowscodecs) # W756: WIC-Gegenpruefung GGIF756
target_compile_options(render_selftest PRIVATE /W3)

# W219 WATERMARK: Release-Version fuer das Alpha-Wasserzeichen (make_alpha.py
# --version bzw. release.sh setzen -DSB_VERSION=0.1.0-alpha.N); leer = "dev".
set(SB_VERSION "" CACHE STRING "Release-Version (leer = Entwickler-Build)")
if(NOT SB_VERSION MATCHES "^[A-Za-z0-9.+-]*$")
  message(FATAL_ERROR "SB_VERSION nur aus A-Z a-z 0-9 . + - (ist: ${SB_VERSION})")
endif()
if(SB_VERSION)
  target_compile_definitions(sb_emu PRIVATE "SB_VERSION_STR=\"${SB_VERSION}\"")
endif()
message(STATUS "SB_VERSION=${SB_VERSION}")
# W420 LOC-CLIPDUMP (Nutzerentscheid 22.11.): steelnet nur mit gleicher Client-Version - Version aus poc-native/VERSION
# zur Build-Zeit (auch Entwickler-Builds), Austausch im Tunnel-HELLO und bei der Anmeldung am Treffpunkt (loc_tun.c).
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/../VERSION SB_NET_VERSION LIMIT_COUNT 1)
string(STRIP "${SB_NET_VERSION}" SB_NET_VERSION)
if(NOT SB_NET_VERSION MATCHES "^[A-Za-z0-9.+-]+$")
  message(FATAL_ERROR "poc-native/VERSION ungueltig (${SB_NET_VERSION})")
endif()
foreach(t sb_emu loc_net_selftest)
  target_compile_definitions(${t} PRIVATE "SB_NET_VERSION=\"${SB_NET_VERSION}\"")
endforeach()
# REL-DEFENDER-FP: Dateieigenschaften (VERSIONINFO) der ausgelieferten Client-Dateien, Version aus
# SB_VERSION bzw. poc-native/VERSION. Nur Ressource (passt in die bestehende .rsrc-Seite).
include(${CMAKE_CURRENT_SOURCE_DIR}/src/sb_verinfo.cmake)
sb_add_verinfo(sb_ldr "Steelbound client loader")
sb_add_verinfo(sb_emu "Steelbound client core")
# W585 ICONS: Programm-Icon (Explorer/Taskleiste) an sb_ldr.exe, Fensterklassen-Icon an sb_emu.dll
# (sb_ldr-Ressourcen sind zur Laufzeit vom XBE-Header verdeckt). Nur Ressourcen, keine neuen Importe
# ausser LoadIconA in sb_emu.dll. Quelle: tools/icons/make_icons.py.
target_sources(sb_ldr PRIVATE src/sb_ldr_icon.rc)
target_sources(sb_emu PRIVATE src/sb_emu_icon.rc)

# W116: Edition an alle C-Ziele (nur community setzt etwas)
if(SB_EDITION_COMMUNITY)
  foreach(t sb_ldr sb_emu sbc_probe input_selftest render_selftest iso_vfs_check loc_net_selftest)  # 0.6.0: loc_net_selftest bindet loc_tun_netrep.c (sb_edition.h) ein
    target_compile_definitions(${t} PRIVATE SB_EDITION_COMMUNITY=1)
    if(t STREQUAL "sb_emu" AND SB_RELEASE_DEBUGINFO STREQUAL "name")
      target_link_options(${t} PRIVATE "/PDBALTPATH:sb_emu.pdb")  # W538 AVLINK
    elseif(NOT (t STREQUAL "sb_emu" AND SB_RELEASE_DEBUGINFO STREQUAL "off"))
      target_link_options(${t} PRIVATE "/PDBALTPATH:%_PDB%")
    endif()
    if(SB_LOC_PLAY)
      target_compile_definitions(${t} PRIVATE SB_LOC_PLAY=1)
    endif()
  endforeach()
endif()

# Default-Config neben die Binaries legen
# W116: community kopiert eine Fassung mit geleerten xbe_path/media_root
# (private Rechnerpfade; der Spieler waehlt sein Abbild im Launcher),
# private unveraendert die Repo-Datei.
# W152 COMM-CFG: community nimmt die Spieler-cfg sb_player.cfg (keine
# Test-Voreinstellungen) und legt sie als sb_native.cfg ab; Tests nutzen
# weiter sb_native.cfg.
set(SB_CFG_SRC ${CMAKE_CURRENT_SOURCE_DIR}/sb_native.cfg)
# W180 EXPORT: im Community-Export liegt die Spieler-cfg bereits als
# sb_native.cfg (Positivliste sb_player.cfg => sb_native.cfg, ohne die
# private Test-cfg) -> dann diese nehmen.
if(SB_EDITION_COMMUNITY AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sb_player.cfg)
  set(SB_CFG_SRC ${CMAKE_CURRENT_SOURCE_DIR}/sb_player.cfg)
endif()
if(SB_EDITION_COMMUNITY)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SB_CFG_SRC})
  file(READ ${SB_CFG_SRC} _sb_cfg)
  string(REGEX REPLACE "(^|\n)xbe_path=[^\r\n]*" "\\1xbe_path=" _sb_cfg "${_sb_cfg}")
  string(REGEX REPLACE "(^|\n)media_root=[^\r\n]*" "\\1media_root=" _sb_cfg "${_sb_cfg}")
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/sb_native.community.cfg "${_sb_cfg}")
  set(SB_CFG_SRC ${CMAKE_CURRENT_BINARY_DIR}/sb_native.community.cfg)
endif()
add_custom_command(TARGET sb_emu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${SB_CFG_SRC}
    $<TARGET_FILE_DIR:sb_emu>/sb_native.cfg)
# W76: Eingabe-Profile neben die Binaries legen
add_custom_command(TARGET sb_emu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_CURRENT_SOURCE_DIR}/profiles
    $<TARGET_FILE_DIR:sb_emu>/profiles)
# W142: Sprachdateien neben die Binaries legen (de.lang; en ist eingebaut)
add_custom_command(TARGET sb_emu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${SB_LANG_DIR}
    $<TARGET_FILE_DIR:sb_emu>/lang)
# W879 (#263): Community-Standardbewaffnungen (Zeerust_, mit Erlaubnis) wie im Paket nach data/ (Client loc_wpreset,
# Launcher LoC > Tools lesen <Programmordner>/data/loc_loadouts_community.txt)
add_custom_command(TARGET sb_emu POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_CURRENT_SOURCE_DIR}/../data
    $<TARGET_FILE_DIR:sb_emu>/data)
# W142: Sprach-Konsistenz bei jedem Build pruefen (Fehler = Build rot)
add_custom_target(lang_check ALL
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/scripts/lang_check.py
    ${CMAKE_CURRENT_SOURCE_DIR}/..
  WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/..)

# W210: synthetic offscreen capture, MF encoder and fallback (no game).
add_executable(clip_selftest tests/clip_selftest.c src/render_clip.c src/render_dsc.c src/render_vabudget.c) # W817: Adressraum-Regel
target_include_directories(clip_selftest PRIVATE src)
target_compile_options(clip_selftest PRIVATE /W3)

# W637 CFG-TABLE: cfg-Schluesseltabelle (sortiert, Standardwerte, Setter, mitgelieferte cfg ohne unbekannte Schluessel).
add_executable(hcfg_selftest tests/hcfg_selftest.c)
target_include_directories(hcfg_selftest PRIVATE src)
target_compile_definitions(hcfg_selftest PRIVATE "HCFG_SELFTEST_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"")
target_compile_options(hcfg_selftest PRIVATE /W3)
if(SB_EDITION_COMMUNITY)
  target_compile_definitions(hcfg_selftest PRIVATE SB_EDITION_COMMUNITY=1)
  if(SB_LOC_PLAY)
    target_compile_definitions(hcfg_selftest PRIVATE SB_LOC_PLAY=1)
  endif()
endif()

# W713 PROTON-DIAG: Umgebungs-Erkennung mit simulierten Werten (Windows, Wine, Proton, GE-Proton/umu), DXVK/wined3d,
# Grafiktreiber-Familie, Meilenstein-Kette (Format, Auswertung, Fristen, Ursachen), Absturz-Datensatz mit compat/ms.
add_executable(compat_selftest tests/compat_selftest.c src/sb_compat.c src/sb_mstone.c src/sb_crashtel.c)
target_include_directories(compat_selftest PRIVATE src)
target_compile_options(compat_selftest PRIVATE /W3)

# W768 PERF-REPORT: reiner Kern des Leistungsberichts (Statistik, Engpass, Problemfenster, Zeile/Vorschau, Warteschlange).
add_executable(perfrep_selftest tests/perfrep_selftest.c src/sb_perfrep_core.c src/sb_crashtel.c src/sb_mstone.c
  src/sb_gpumem.c) # W780: Auswahlregel/Klassen des Grafikspeichers
target_include_directories(perfrep_selftest PRIVATE src)
target_compile_options(perfrep_selftest PRIVATE /W3)

# W859 SLOW-PC (#259): reiner Kern der Langsamer-PC-Erkennung (Ticks/Wartezeit, Ursache, Datei fuer den Launcher).
add_executable(slowpc_selftest tests/slowpc_selftest.c src/loc_slowpc_core.c src/sb_perfrep_core.c src/sb_crashtel.c
  src/sb_mstone.c src/sb_gpumem.c)
target_include_directories(slowpc_selftest PRIVATE src)
target_compile_options(slowpc_selftest PRIVATE /W3)

# W787 NOTIFY (#226): reiner Kern des Benachrichtigungssystems (Warteschlange, Entprellen, Stufen, Platzwahl).
add_executable(notify_selftest tests/notify_selftest.c src/notify_core.c)
target_include_directories(notify_selftest PRIVATE src)
target_compile_options(notify_selftest PRIVATE /W3)

# W789 CTRL-LIGHT-OVERLAY (#244): reiner Kern der Controller-Lampen-Anzeige (Lampentabelle, Filter, Vorrang,
# Entprellen, Tastentext je Geraet, Platz unten mittig).
add_executable(ctrl_light_selftest tests/ctrl_light_selftest.c src/ctrl_light_core.c)
target_include_directories(ctrl_light_selftest PRIVATE src)
target_compile_options(ctrl_light_selftest PRIVATE /W3)

# W255: Video-Export - Zeitachse, Farbwandlung, synthetische MP4 (kein Spiel, kein Fenster).
add_executable(vexp_selftest tests/vexp_selftest.c src/vexp_enc.c)
target_include_directories(vexp_selftest PRIVATE src)
target_compile_options(vexp_selftest PRIVATE /W3)
target_link_options(vexp_selftest PRIVATE /LARGEADDRESSAWARE) # wie sb_ldr (4-GB-Adressraum)
