/* launcher_gui_hangar_hx.h - Treffer-IDs des Hangar-Fensters (launcher_gui_hangar.c), fuer die Selbsttests ausgelagert
 * (W922). Neue IDs nur hinten anfuegen: launcher_gui_test_w897.c spiegelt die Reihenfolge als T_*. ASCII-Quelltext. */
#ifndef LAUNCHER_GUI_HANGAR_HX_H
#define LAUNCHER_GUI_HANGAR_HX_H

enum {
    HX_NONE = 0, HX_NAV, HX_HELP, HX_UNDO, HX_PILOT, HX_VTROW, HX_CELL, HX_DETPAT, HX_A_WS, HX_A_LIV, HX_SAVE_LIV,
    HX_PAINT, HX_RESET_VT, HX_SAVE_WS, HX_RESET_WS, HX_SAVE_PAT, HX_A_COL, HX_RESET_PAT, HX_SAVE_ALL, HX_RESET_ALL,
    HX_NEWP_CHANGE, HX_NEWP_FACTORY, HX_C_KIND, HX_C_ORIGIN, HX_C_ITEM, HX_C_IMPORT, HX_C_APPLY, HX_C_APPLYVT,
    HX_C_PACK, HX_C_RENAME, HX_C_EDIT, HX_C_VIEWGB, HX_C_SHOWLIB, HX_C_REMOVE, HX_C_CLEAR, HX_C_SEARCH,
    HX_S_EXPORT, HX_S_PACK, HX_D_CANCEL, HX_D_OK, HX_D_BACK, HX_AP_ITEM, HX_AP_ENTRY, HX_AP_PILOT, HX_AP_NEWP,
    HX_AP_VTMODE, HX_AP_VTPICK, HX_AP_VTALL, HX_AP_VTNONE, HX_AP_PAT, HX_AP_WSSCOPE, HX_AP_WSFROM, HX_AP_OVW, HX_RS_WS,
    HX_RS_PAT, HX_RS_WHERE, HX_DT_NAME, HX_DT_DESC, HX_DT_PAT, HX_DT_VT, HX_DD_ITEM, HX_DD_CLOSE, HX_SCROLLBAR, HX_TIP,
    HX_BLOCK, HX_C_ORIGIN_DD,
    /* W897 2b: Paint shop, Farbwahl, Farben fuer neue Piloten. HX_P_SAVECOL_OLD: seit W922 ohne Knopf ("Save as new..."
     * fragt Livery oder Schema), der Platz bleibt fuer die Test-Spiegel */
    HX_P_START, HX_P_PAT, HX_P_ALL, HX_P_RESETPAT, HX_P_COPYTO, HX_P_COPY, HX_P_SWATCH, HX_P_SLIDER, HX_P_CPART,
    HX_P_PPART, HX_P_RPART, HX_P_ROW, HX_P_SIL, HX_P_THUMB, HX_P_VT, HX_P_SAVECOL_OLD, HX_P_SAVENEW, HX_P_SAVEAPPLY,
    HX_PK_CHIP, HX_PK_RECENT, HX_PK_ALL, HX_PK_MORE, HX_NEWP_LIV, HX_NEWP_COL, HX_NEWP_COLFAC, HX_P_NAME,
    /* W897 2c */
    HX_LOOK, HX_S_ITEM, HX_S_IMPORT, HX_S_NAME,
    /* W897 2d: Weapon shop (HX_W_SAVENEW = "Save as new...") */
    HX_W_VT, HX_W_TYPE, HX_W_SLOT, HX_W_START, HX_W_CMP, HX_W_RESETT, HX_W_RESETVT, HX_W_USE, HX_W_SAVENEW, HX_W_SAVEAPPLY,
    HX_W_NAME, HX_C_WEDIT,
    /* W922 HANGAR-EDIT: Save (eigenen Eintrag ueberschreiben), Undo last save, Pack-Inhalt, Edit auf der Karte,
     * Livery/Schema im Speichern-Dialog, alle Piloten im Apply-Dialog */
    HX_W_SAVE, HX_P_SAVE, HX_W_MODE, HX_UNDOSAVE, HX_C_CEDIT, HX_DT_AS, HX_AP_PALL,
    /* W922 Nachtrag 2: Rueckfrage "ungespeicherte Aenderungen" (Discard), VTs des Eintrags zuerst, Sammlung:
     * Mehrfachauswahl, Auswahl entfernen/leeren, Sortierung, Entfernen-Link */
    HX_LV_DISCARD, HX_W_FIRST, HX_C_SEL, HX_C_RMSEL, HX_C_SELCLR, HX_C_SORT,
    /* W925 HANGAR-PILOT-EDIT: Modus Edit pilot / Make collection item (arg 0 / 1), Pilot waehlen, Save to pilot,
     * Export to collection..., Undo last save (Pilot, arg = Shop 0 Weapon / 1 Paint), Pilots -> Weapon shop,
     * Export-Auswahl (VT, Alle, Keine, Typ A/B/C) */
    HX_W_PMODE, HX_P_PMODE, HX_W_PILOT, HX_P_PILOT, HX_W_TOPILOT, HX_P_TOPILOT, HX_W_EXPORT, HX_P_EXPORT, HX_PE_UNDO,
    HX_WSHOP, HX_EX_VT, HX_EX_ALL, HX_EX_NONE, HX_EX_TYPE,
    /* W928 HANGAR-INSIGNIA: Befehl (arg = IDI_* aus launcher_gui_insig.h), Platz waehlen, Haken je Platz, Alle/Keine,
     * Zeichenflaeche, Farbfeld, R/G/B (0..2), Kontrast/Helligkeit (0/1), Copy to, Swap with, Clear slot, Save to another
     * slot, Undo slot change, Revert, Pack exportieren/importieren, Import-Dialog: Eintrag, Alle/Keine, Modus, Zielplatz;
     * Import-Vorschau Modus (arg = INSIG_MODE_*) */
    HX_I_CMD, HX_I_SLOT, HX_I_MARK, HX_I_MARKALL, HX_I_CANVAS, HX_I_PAL, HX_I_RGB, HX_I_IMPSL, HX_I_COPY, HX_I_SWAP,
    HX_I_CLEARSLOT, HX_I_SAVEAS, HX_I_SLOTUNDO, HX_I_REVERT, HX_I_PEXPORT, HX_I_PIMPORT, HX_II_ENT, HX_II_ALL, HX_II_MODE,
    HX_II_SLOT, HX_I_IMPMODE,
    /* W927 HANGAR-APPLY-MATRIX: Apply aus der Collection - Auswahl je VT und TYPE A/B/C bzw. Pattern: Zelle (arg = vt * 4
     * + Spalte), ganze Zeile (arg = vt), ganze Spalte, Alle, Keine, nur abweichende */
    HX_AP_MCELL, HX_AP_MROW, HX_AP_MCOL, HX_AP_MALL, HX_AP_MNONE, HX_AP_MCHG
};

/* HX_UNDOSAVE: arg = Quelle */
enum { HG_US_WEAPON = 0, HG_US_PAINT, HG_US_COLL };

#endif
