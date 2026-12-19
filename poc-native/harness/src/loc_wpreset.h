/* loc_wpreset.h - W873 LOADOUT-DEFAULTS (#263, Prototyp): Standard-Bewaffnungen TYPE A/B/C fuer neue LoC-Piloten.
 * Regeln: loc_wpreset_rule.h. Installation: loc_boot.c (Bytevergleich). */
#ifndef LOC_WPRESET_H
#define LOC_WPRESET_H

/* FUN_0010E290 (Neuanlage eines Piloten, alle Modi): "call 0x127890" nach der Werks-Fuellung, vor dem Speichern. */
#define LOC_WPRESET_SITE 0x10E2CCu

/* Community-Tabelle im Installationsordner (neben sb_ldr.exe/Steelbound.exe); Standard fuer loc_wpreset_file = "".
 * Launcher-Option "Community default loadouts" und "Jetzt uebernehmen" lesen dieselbe Datei. */
#define LOC_WPRESET_TABLE_REL "data\\loc_loadouts_community.txt"
#define LOC_WPRESET_TABLE_REL_W L"data\\loc_loadouts_community.txt"

/* Schalter und Tabellen uebernehmen; 1 = Eingriff setzen (loc_wpreset=1 und/oder W897 loc_wpreset_colors=1). */
int loc_wpreset_init(void);
/* Ziel fuer den call rel32 an LOC_WPRESET_SITE (cdecl, zwei Argumente wie FUN_00127890). */
void *loc_wpreset_hook(void);

#endif
