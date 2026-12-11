/* loc_botload.h - W705 BOT-VTPICK: VT-Tabelle und Waffen-Presets der LoC-Bots - reiner Kern.
 *
 * Reines Modul ohne Spielspeicher, Log oder Konfiguration (Spiel, Launcher und Selbsttests binden es gleich ein).
 * Inhalt: die 31 spielbaren VT-Typen der Disc 1.0 (Typ 0..31 ohne 4 "Dammy"; Namen, Generation, Zuladung STD und
 * erlaubte Haupt-/Nebenwaffen aus eng_data.eng und der Rollen-/Waffenlisten-Tabelle, Belege
 * orchestra/kampagne/LOC_BOTS_VT_WAFFEN_DATEN.md), je VT 1-3 Waffen-Presets, die zur Bot-KI und zum Archetyp passen
 * (nur aus den erlaubten Listen, Summe Gewicht <= STD, Ausgangspunkt die Hangar-Standardbewaffnung des Spiels,
 * Zeigertabelle 0x2810B0, LOC_BOT.md §13), und die Reihenfolge fuer die Auswahl (nach Generation, darin nach
 * Conquest-Preis).
 *
 * Waffen-IDs sind die des Spiels: Hauptwaffe 0..22 (wepdat Block 0), Nebenwaffe 0..32 (Block 1), LBL_NONE = leer.
 * Das Spiel bildet den Waffensatz nach seiner Ausruestungsregel (W803, lbl_rule aus den echten Tabellen, loc_bot.c);
 * passt ein Preset dort nicht, waehlt der Bot selbst (bot_pick_loadout, ebenfalls nach der Regel). */
#pragma once
#include <stdint.h>

#define LBL_NTYPES 32  /* VT-Typ 0..31 (32..34 ohne Rollenliste, nie spielbar) */
#define LBL_NPLAY 31   /* spielbar: alle ausser Typ 4 */
#define LBL_MAXP 3     /* Presets je VT */
#define LBL_NONE 0xFFu
#define LBL_NMAIN 23
#define LBL_NSUB 33

/* Art eines Presets (Anzeige; Sprachschluessel lbl_preset_key) */
enum { LBL_P_STD = 0, LBL_P_CLOSE, LBL_P_LONG, LBL_P_SNIPER, LBL_P_ARTY, LBL_P_MISSILE, LBL_P_RAIL, LBL_P_N };

typedef struct {
    uint8_t kind;      /* LBL_P_* */
    uint8_t main[3];   /* Haupt-IDs, LBL_NONE = leer (dicht von vorn) */
    uint8_t sub[3];    /* Neben-IDs (dicht von vorn); W803: nur frei waehlbare Waffen, feste setzt die Regel (lbl_rule) dazu.
                        * Leer nur, wenn der VT Nebenslot 1 fest hat (ohne Nebenwaffe stuerzt das Spiel im VT-Init ab, W662) */
} lbl_preset;

/* 1 = Typ spielbar (0..31 ohne 4). */
int lbl_playable(int vt);
/* Anzeigename (Disc), Generation 1..3, Conquest-Preis (eng +0xA0), Zuladung STD (eng +0xB4); unbekannt: "", 0. */
const char *lbl_vt_name(int vt);
int lbl_vt_gen(int vt);
int lbl_vt_price(int vt);
int lbl_vt_cap(int vt);
/* Presets: Anzahl (0 = nicht spielbar) und Eintrag (NULL bei ungueltig). */
int lbl_npresets(int vt);
const lbl_preset *lbl_preset_get(int vt, int p);
/* Preset fuer zufaellige/Generation-Bots: deterministisch aus Seed (gleich auf allen Clients). */
int lbl_pick_auto(int vt, uint32_t seed);
/* Auswahlreihenfolge (Overlay/Launcher): i = 0..LBL_NPLAY-1 -> Typ; Typ -> i (-1 = nicht spielbar). */
int lbl_order_vt(int i);
int lbl_order_index(int vt);
/* Waffen: erlaubt am VT (blk 0 Haupt, 1 Neben), Name, Gewicht (wepdat +0x38). */
int lbl_allowed(int vt, int blk, int id);
const char *lbl_weapon_name(int blk, int id);
int lbl_weapon_weight(int blk, int id);
/* ---- W803 BOT-FIXED-MOUNTS (#245): Ausruestungsregel des Spiels ----
 * Feste Waffen kennt das Spiel nur aus seinen Tabellen (Beleg LOC_BOT_AI §34, BERICHT_M2 "W752"/"W803"):
 *   Slot-Sperre 0x281140[vt][slot] (FUN_00065060; 1 = die Ausruestung wertet die Eingabe nicht aus),
 *   Werks-Ausruestung 0x2810B0[vt][slot] (Pilot-Neuanlage FUN_00127050) = die Waffe im gesperrten Slot,
 *   Auswahlliste 0x285C20/0x285C24[vt*6] ohne die Waffen, die FUN_000CFC10 filtert (Waffe +0xB Bit 0x10) = was ein
 *   Mensch in einen freien Slot legen kann; Haupt- und Nebenslot 1 kann er nicht leeren (FUN_00067B70: nur Slot 2/3).
 * Gewicht sperrt das Spiel nicht (Ausruestung zeigt es nur an; ueber STD sinken Fahrwerte bis MAX, FUN_000BFCA0). Bots
 * bleiben bei Summe <= STD (strenger als ein Mensch, nie darueber). Diese Datei kennt keine festen Waffen: der Aufrufer
 * fuellt lbl_rule aus den Spieltabellen (loc_bot.c zur Laufzeit, Selbsttest aus loc.xbe). */
typedef struct {
    uint8_t fixed[6];       /* Waffen-ID im gesperrten Slot (0..2 Haupt, 3..5 Neben), LBL_NONE = frei */
    uint8_t pick[2][64];    /* 1 = in einem freien Slot waehlbar (blk 0 Haupt, 1 Neben) */
    uint8_t weight[2][64];  /* Gewicht (Waffe +0x38) */
    int n[2];               /* Waffen je Block in den Spieltabellen (<= 64) */
    int cap;                /* Zuladung STD (eng +0xB4) */
} lbl_rule;

/* Waffensatz nach der Regel bilden: feste Slots = Werkswaffe; die Wunschwaffen (Reihenfolge = Vorrang) in die freien
 * Slots ihres Blocks von vorn, nur waehlbare, ohne Doppel (auch nicht neben einer festen); dann bis Summe <= cap freie
 * Slots von hinten leeren (Neben 3,2, Haupt 3,2; Slot 1 nie). out = 6 Waffen-IDs (LBL_NONE = leer). Rueckgabe: 1 =
 * gueltig (lbl_rule_check), 0 = nicht (z. B. Haupt- oder Nebenslot 1 leer; out ist dann trotzdem gefuellt). dropped
 * (darf NULL sein) = Zahl der Wunschwaffen, die nicht im Satz stehen. */
int lbl_rule_apply(const lbl_rule *r, const uint8_t want_main[3], const uint8_t want_sub[3], uint8_t out[6], int *dropped);
/* Gueltig nach der Spielregel: feste Slots exakt, freie Slots leer oder waehlbar, Slot 1 je Block belegt, ohne Doppel je
 * Block, Summe Gewicht <= cap. 1 = gueltig; sonst 0 und Grund in why (darf NULL sein). */
int lbl_rule_check(const lbl_rule *r, const uint8_t w[6], char *why, int cap);
/* Zahl der festen Slots (0 = VT ohne feste Waffen). */
int lbl_rule_nfixed(const lbl_rule *r);
/* Rueckfall: leichteste waehlbare Haupt- und Nebenwaffe (kleinste ID bei Gleichstand) nach der Regel. 1 = gueltig. */
int lbl_rule_basic(const lbl_rule *r, uint8_t out[6]);
/* Preset nach der Regel (wie lbl_rule_apply mit den Waffen des Presets). 1 = gueltig. */
int lbl_preset_apply(int vt, int p, const lbl_rule *r, uint8_t out[6], int *dropped);
/* 6 Waffen-IDs in die Waffenplaetze der Bot-KI (Index wie bot_map.weapon: Haupt-ID, Neben-ID + n_main; leer = none).
 * 0 = eine ID ausserhalb der Tabellen (out bleibt leer). */
int lbl_ids_to_slots(const uint8_t w[6], int n_main, int n_sub, uint16_t out[6], uint16_t none);
/* Regelquelle fuer die Anzeige (Spiel: loc_bot.c meldet seine Leseroutine an; Launcher/Selbsttest: keine). Mit Quelle
 * zeigt lbl_preset_text den Waffensatz, wie der Bot ihn bekommt (feste Waffen in ihrem Slot). */
typedef int (*lbl_rule_fn)(int vt, lbl_rule *r);
void lbl_set_rule_source(lbl_rule_fn fn);

/* Sprachschluessel der Preset-Art. */
const char *lbl_preset_key(int kind);
/* Waffenliste eines Presets als Text "430-sb, Pz-mis / 135-MG, DL-GM" (Laenge oder 0). W803: mit Regelquelle der
 * Waffensatz nach der Regel in Slot-Reihenfolge (feste Waffen eingeschlossen). */
int lbl_preset_text(int vt, int p, char *out, int cap);
/* Selbstpruefung der Tabelle (Selbsttest): 1 = alle Presets erlaubt, ohne Doppel, Gewicht <= STD, mind. eine
 * Hauptwaffe, Reihenfolge vollstaendig; sonst 0 und Text in err. Feste Slots prueft lbl_rule_check mit den Spieldaten. */
int lbl_check(char *err, int cap);
