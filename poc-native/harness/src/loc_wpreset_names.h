/* loc_wpreset_names.h - W892 SHARE: Anzeigenamen fuer VT-Konfigurationen (Line of Contact) - die einzige Quelle.
 *
 * Genutzt vom Launcher (.sbloadout.json lesen/schreiben, launcher_wpjson.c) und vom Werkzeug
 * poc-native/tools/loadouts/ (csv_to_table.py, loadout_json.py lesen diese Datei per Regex: je Liste ein Block
 * "k_lwp_<name>[...] = { ... };" mit genau einem String je Eintrag, "" = kein Eintrag). Format nicht aendern, ohne die
 * Werkzeuge anzupassen (Test tools/loadouts/test_loadouts.py).
 *
 * Waffen-IDs = Index in k_lwp_main / k_lwp_sub (wie loc_wpreset_rule.h, loc_botload), Namen wie im Spiel. Doppelte
 * Namen (Rail-G 24/26, Shld-B 30/32) loest der Leser innerhalb der Waffenliste des VT auf; kein VT fuehrt beide
 * gleichnamigen Waffen (Test). VT-Typ = Index in k_lwp_vt (Pilotblock, 0..31; 4 ohne Waffenlisten). Tank wie
 * lwp_entry.tank: 0 = subtank1, 1 = subtank2, 0xFF = none. Keine Spielbytes. ASCII. */
#ifndef LOC_WPRESET_NAMES_H
#define LOC_WPRESET_NAMES_H

#define LWP_NMAIN 23
#define LWP_NSUB 33
#define LWP_NVTN 32

static const char *const k_lwp_main[LWP_NMAIN] = {
    "270-ri", "200-ar", "270-ar", "315-sb", "315-tr", "315-rf", "320-sr", "355-sb", "355-rf", "430-sb", "HVM-la",
    "370-sr", "M-12", "120-MG", "140-MG", "4A-rec", "77-rec", "Mk21-R", "Mk34-R", "As-mis", "Pz-mis", "PPNG-S",
    "MKR-la",
};

static const char *const k_lwp_sub[LWP_NSUB] = {
    "DP-mis", "TP-mis", "DL-GM", "67-CG", "80-CG", "100-CG", "135-MG", "370-Hw", "550-Hw", "NPM", "8-MLR", "12-MLR",
    "205-PT", "22b-PT", "Stun-R", "Cut-B", "Bang-N", "GND", "T-GND", "FMTHR", "- - -", "AVTDV", "AVTM", "AVTGM",
    "Rail-G", "MM", "Rail-G", "660-Hw", "305-Hw", "Gauss", "Shld-B", "SL-GM", "Shld-B",
};

static const char *const k_lwp_vt[LWP_NVTN] = {
    "Vitzh", "M-Vitzh", "Vortex", "Juggernaut", "", "Falchion", "Blade", "Decider",
    "Scareface", "Scareface A1", "Prominence M1", "Prominence M2", "Prominence M3", "Scareface II", "Rapier", "Quasar",
    "Jaralaccs C", "Jaralaccs NSR", "Jaralaccs N", "Regal Dress N", "Regal Dress A", "Behemoth", "Maelstrom", "Sheepdog",
    "Garpike", "Siegeszug", "Colt Executive", "Colt", "Jaralaccs Macabre", "Earthshaker", "Yellow Jacket",
    "Decider Volcanic",
};

/* Tank: Name -> Wert (lwp_entry.tank) */
static const char *const k_lwp_tank[3] = { "subtank1", "subtank2", "none", };
static const unsigned char k_lwp_tank_val[3] = { 0x00, 0x01, 0xFF };

#endif
