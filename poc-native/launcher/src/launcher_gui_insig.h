#pragma once
/* launcher_gui_insig.h - W554 INSIGNIA-EDITOR: Befehls-Ids des Abzeichen-Editors und Selbsttest-Zugriff. Seit W928 ist
 * der Editor die Hangar-Seite "Insignia" (launcher_gui_hangar_insig.inc); die IDI_* sind dort die Befehle (Knoepfe,
 * Tastenkuerzel-Tabelle). launcher_gui_insig.c, launcher_gui_test_insig.c. */
#include "launcher_insig.h"

#define IDI_NOTE 901
#define IDI_SLOTL 902
#define IDI_SLOT 903
#define IDI_IMPORT 904
#define IDI_EXPORT 905
#define IDI_SAVE 906
#define IDI_TOOL0 910 /* + INS_T_* */
#define IDI_GRID 917
#define IDI_UNDO 920
#define IDI_REDO 921
#define IDI_FLIPH 922
#define IDI_FLIPV 923
#define IDI_ROT 924
#define IDI_CLEAR 925
#define IDI_SHL 926
#define IDI_SHU 927
#define IDI_SHD 928
#define IDI_SHR 929
#define IDI_R 930
#define IDI_G 931
#define IDI_B 932
#define IDI_OWNPAL 935
#define IDI_DITHER 936
#define IDI_SHARP 937
#define IDI_STAT 940
#define IDI_IMP_OK 941
#define IDI_IMP_NO 942
#define IDI_CLOSE 943
#define IDI_MODE0 945 /* W560: + INSIG_MODE_* (Auto / Logo / Foto), ersetzt den Dithering-Schalter */
#define IDI_CON 948   /* W560: Kontrast (nur in der Import-Vorschau, statt R/G/B) */
#define IDI_BRI 949   /* W560: Helligkeit */
#define IDI_CONL 950
#define IDI_BRIL 951
#define IDI_ACOL0 960 /* W575: + 0..7 = Tastenkuerzel 1..8 (erste Farbzeile), nur aus der Tastenkuerzel-Tabelle */

HACCEL insig_acc_create(void); /* W575 AV-070: Tastenkuerzel des Abzeichen-Dialogs (statt GetKeyState) */

enum { INS_T_PEN, INS_T_ERASE, INS_T_FILL, INS_T_PICK, INS_T_LINE, INS_T_RECT, INS_T_ELLI, INS_T_N }; /* = IED_T_* */

extern const char *g_ins_last_status; /* Selbsttest: letzte Meldung */
int insig_decode_file(const wchar_t *path, int sharp, uint32_t **out, int *ow, int *oh);
/* W560: wie insig_decode_file, aber laengere Seite hoechstens maxdim (Dialog: INSIG_IMPORT_WORK). */
int insig_decode_file_ex(const wchar_t *path, int sharp, int maxdim, uint32_t **out, int *ow, int *oh);
const insig_imp_info_t *insig_test_import_info(void); /* W560: letzte Import-Analyse */
void insig_test_import_set(int mode, int contrast, int bright); /* W560: Regler wie im Dialog */
int insig_import_path(const wchar_t *path);
int insig_export_path(const wchar_t *path, const insig_t *in);
int insig_gui_save(void);
HWND insig_test_open(HWND owner);
void insig_test_close(void);
void insig_test_reset(void); /* W936 */
insig_t *insig_test_cur(void);
int insig_test_import_on(void);
void insig_test_cmd(int id);
void insig_test_mouse(int tool, int x0, int y0, int x1, int y1, int col);
int insig_test_slot(int s);
int insig_test_dirty(void);
/* W928: Hangar-Seite Insignia */
int insig_test_saveas(int s);        /* "Save to another slot..." -> Platz s; Rueckgabe bearbeiteter Platz, -1 = nicht moeglich */
int insig_test_state(int what, int arg); /* 0 Platz, 1 belegt, 2 beschaedigt, 3 Undo-Schritte, 4 Haken, 5 Dialog, 6 Pack-
                                          * Eintraege, 7 Pack-Modus, 8 Seite, 9 Eintrag gewaehlt, 10 Beispielmodus */
void insig_test_pk_slot(int i, int s);
void insig_test_px(const char *name, const char *author, const char *desc);
int insig_test_click(int id, int arg);
int insig_test_dd(int id, int arg, int val); /* Auswahlliste oeffnen, Eintrag mit Wert val waehlen; 1 = ok */
int insig_test_rescan(void);
