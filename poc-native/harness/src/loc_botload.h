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
 * Das Spiel prueft beim Anwenden zusaetzlich gegen die echten Tabellen (loc_bot.c); passt ein Preset dort nicht,
 * waehlt der Bot wie bisher selbst (bot_pick_loadout). */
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
    uint8_t sub[3];    /* Neben-IDs, mindestens eine (ohne Nebenwaffe stuerzt das Spiel im VT-Init ab, W662) */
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
/* Preset in die 6 Waffenplaetze der Bot-KI umsetzen (Index wie bot_map.weapon: Haupt-ID, Neben-ID + n_main; leer = none).
 * allowed = erlaubte Waffen des VT aus den echten Spieltabellen (Bit i = bot_map.weapon[i]). 1 = jede Waffe vorhanden
 * und erlaubt; 0 = nicht umsetzbar (out bleibt leer, Aufrufer waehlt selbst). */
int lbl_to_slots(int vt, int p, int n_main, int n_sub, uint64_t allowed, uint16_t out[6], uint16_t none);
/* Sprachschluessel der Preset-Art. */
const char *lbl_preset_key(int kind);
/* Waffenliste eines Presets als Text "430-sb, Pz-mis / 135-MG, DL-GM" (Laenge oder 0). */
int lbl_preset_text(int vt, int p, char *out, int cap);
/* Selbstpruefung der Tabelle (Selbsttest): 1 = alle Presets erlaubt, ohne Doppel, Gewicht <= STD, mind. eine Haupt-
 * und eine Nebenwaffe, Reihenfolge vollstaendig; sonst 0 und Text in err. */
int lbl_check(char *err, int cap);
