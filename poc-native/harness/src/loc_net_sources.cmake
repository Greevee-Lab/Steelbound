# loc_net_sources.cmake - W899 FUZZ-BUILD: EINE Liste der LoC-Netzmodule des Clients.
# Genutzt von harness/CMakeLists.txt (sb_emu, loc_net_selftest, sb_bearssl) und tests/fuzz/proj_net, damit neue
# Module dort automatisch mitkommen. Neue Netzmodule nur HIER eintragen.
#   SB_LOC_TUN_FULL   UDP-Transport (W324/W464, Modulkarte BERICHT_M2 W464); proj_net bindet diese per #include
#                     hinter den Socket-Ersatz (fz_net_stubs.h) ein (erzeugte Kopfdatei fz_tun_unity.h)
#   SB_LOC_SEC_SRC    Sicherheitsprotokoll v2 + Gastfilter + LAN-Kern (W334/W454, /sdl /W4 /WX im Harness)
#   SB_BEARSSL_SRC    BearSSL-Teilkopie (W407)
#   SB_LOC_NET_DEPS   reine Module, die Transport/Netzkern brauchen (ohne Sockets; wie loc_net_selftest)
# loc_net_core.c und loc_netsim.c stehen bewusst nicht hier (Fuzz: per #include bzw. Attrappe).
set(SB_HARNESS_DIR ${CMAKE_CURRENT_LIST_DIR}/..)

# W324 LOC-NETPLAY / W464 NET-CORE: Transport in Module aufgeteilt (gemeinsamer Zustand loc_tun_int.h)
set(SB_LOC_TUN_FULL
  ${SB_HARNESS_DIR}/src/loc_tun.c
  ${SB_HARNESS_DIR}/src/loc_tun_link.c
  ${SB_HARNESS_DIR}/src/loc_tun_wire.c
  ${SB_HARNESS_DIR}/src/loc_tun_lobby.c
  ${SB_HARNESS_DIR}/src/loc_tun_pub.c
  ${SB_HARNESS_DIR}/src/loc_tun_lan.c # W454 LOC-LAN-MODE: Entdeckung im LAN (ohne steelnet)
  ${SB_HARNESS_DIR}/src/loc_tun_live.c # W482 LIVE-MATCH: Xbox-Live-Sessions ueber steelnet
  ${SB_HARNESS_DIR}/src/loc_tun_netrep.c # W496 NET-TELEMETRY: Netzbericht an steelnet (nur mit Zustimmung)
  ${SB_HARNESS_DIR}/src/loc_tun_lq.c # W707 NET-POLISH: Leitungsqualitaet (F3/F11/Netzbericht)
  ${SB_HARNESS_DIR}/src/loc_tun_menu.c # W541 MENU-WIDGET: menu_info (Lobby-Uebersicht + Kampagne fuer das Hauptmenue-Widget)
)

# W334 LOC-SEC-CLIENT: Sicherheitsprotokoll v2 + Gastfilter; W454: loc_lan = reiner LAN-Kern (beide Fassungen)
set(SB_LOC_SEC_SRC
  ${SB_HARNESS_DIR}/src/sb_tls.c
  ${SB_HARNESS_DIR}/src/sb_e2e.c
  ${SB_HARNESS_DIR}/src/loc_guard.c
  ${SB_HARNESS_DIR}/src/loc_lan.c
)

# W407 CRYPTO-PORTABLE: X25519 und AES-256-GCM aus einer unveraenderten Teilkopie von BearSSL 0.6 (MIT)
set(SB_BEARSSL_SRC
  ${SB_HARNESS_DIR}/third_party/bearssl/src/symcipher/aes_ct.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/symcipher/aes_ct_enc.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/symcipher/aes_ct_ctr.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/hash/ghash_ctmul.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/aead/gcm.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/ec/ec_c25519_m31.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/codec/ccopy.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/codec/dec32be.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/codec/enc32be.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/codec/dec32le.c
  ${SB_HARNESS_DIR}/third_party/bearssl/src/codec/enc32le.c
)

set(SB_LOC_NET_DEPS
  ${SB_HARNESS_DIR}/src/loc_rule.c
  ${SB_HARNESS_DIR}/src/loc_botroster.c # W668
  ${SB_HARNESS_DIR}/src/loc_botload.c # W705
  ${SB_HARNESS_DIR}/src/loc_chat.c
  ${SB_HARNESS_DIR}/src/loc_route.c
  ${SB_HARNESS_DIR}/src/loc_live.c
  ${SB_HARNESS_DIR}/src/loc_camp.c
  ${SB_HARNESS_DIR}/src/loc_campext.c # W824
  ${SB_HARNESS_DIR}/src/sb_sha256.c
  ${SB_HARNESS_DIR}/src/sb_crashtel.c # W522
  ${SB_HARNESS_DIR}/src/sb_mstone.c # W713 (Meilenstein-Namen im Absturz-Datensatz)
  ${SB_HARNESS_DIR}/src/sb_perfrep_core.c # W768: Warteschlange der Leistungsberichte (Versand am Treffpunkt)
  ${SB_HARNESS_DIR}/src/loc_menuinfo.c # W541 (W907: mit lmi_parse)
  ${SB_HARNESS_DIR}/src/loc_json.c # W907 OFF-SELFTEST: Mini-JSON-Leser js_* (vorher loc_tun_lobby.c)
  ${SB_HARNESS_DIR}/src/loc_netwarn_rule.c # W726 NET-INDICATOR
  ${SB_HARNESS_DIR}/src/loc_natclass.c # W751
  ${SB_HARNESS_DIR}/src/loc_netpilots.c # W788 NET-PANEL-PILOTS
)
