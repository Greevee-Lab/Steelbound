/* loc_items.h - W924 CAMP-ITEM-DROPS (K22, #269): Item-Drops der Kampagne (LoC 1.0) beobachten und im Test erzwingen.
 * Befund und Tabelle: docs/loc/LOC_CAMPAIGN.md "Item-Drops (W924)". */
#pragma once

/* loc_boot.c: Protokoll von Drop-Wurf (FUN_000F2750) und Gutschrift (FUN_000FEDC0), Schutz gegen Zug 0 und leeren
 * eigenen Eintrag; TEST loc_test_item_drop=1 laesst den Wurf immer gelingen (nur Testlaeufe, Standard 0). */
void loc_items_install(void);
