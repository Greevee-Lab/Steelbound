/* bot_api.h - W661 BOT-AI: Schnittstelle der eigenen Bot-KI fuer Line of Contact (reines Modul).
 *
 * Reines C ohne Spielspeicher, Sockets, Logging, Konfigurationsdateien, Threads oder Zeitabfragen
 * (Selbsttest tests/bot_selftest.c mit Ersatzwelt). Die Anbindung ans Spiel macht loc_bot.c (W662).
 * Vereinbarungen nach orchestra/kampagne/KONZEPT_LOC_BOTS.md §3.1 (verbindlich):
 *  - Einheiten: Meter, Sekunden, Radiant, m/s. Ein Tick = 50 ms (20 Hz). tick = Entnahme-Index des Bot-Platzes.
 *  - Achsen: Boden-Ebene x/z, y nach oben. Gier 0 = Richtung +z, positiv = Drehung zu +x (von oben im
 *    Uhrzeigersinn), Bereich (-pi, pi]. Vorwaerts = (sin gier, 0, cos gier). Nick positiv = nach oben.
 *  - Rumpf (hull_yaw) und Waffenarm (aim_yaw/aim_pitch, Welt-Gier) getrennt; nicht lesbar -> aim = hull, Bit aus.
 *  - Plaetze 0..9, Seite 0/1; Battle Royal: Seite -1 (alle sind Gegner).
 *  - Jede Feldgruppe hat ein valid-Bit; fehlende Gruppen -> die KI spielt mit Rueckfallregeln weiter.
 *  - Alle Annahmen Eingabe -> Bewegung stehen als Zahlen in bot_vehicle_model (Platzhalter, W660/W662 messen).
 *  - bot_think genau einmal je (Platz, tick); derselbe tick erneut -> gespeicherter Satz.
 *  - Zufall nur bot_rand(seed, tick, platz, zweck); Mathematik nur bot_math (keine CRT-Transzendenten).
 *  - Gleiche Eingabe -> bitgleiche Ausgabe. bot_state ist ein Block ohne Zeiger (memcpy-faehig, Rollback).
 * Keine Eingaben loggen: das Modul liefert nur Zaehler (bot_state.ctr). */
#pragma once
#include <stdint.h>

#define BOT_API_VERSION 1u          /* Code-Stand der Schnittstelle (Hallo-Paket: zusammen mit bot_version()) */

#define BOT_MAX_VT 10               /* Plaetze */
#define BOT_WSLOTS 6                /* je VT: 0..2 Haupt, 3..5 Neben */
#define BOT_MAX_WEAPONS 64          /* Waffentabelle (Haupt und Neben in einer Liste) */
#define BOT_MAX_VT_TYPES 40
#define BOT_MAX_BUILDINGS 256
#define BOT_MAX_BASES 16            /* W696: 8 -> 16 (LoC-Basentabellen bis 12: Karte 14, Karte 20 11, Karte 02 9) */
#define BOT_MAX_CONTAINERS 4
#define BOT_MAX_GOALS 16            /* statische Ziele mit Distanzfeld (Basen, Containerpunkte, Spawns); W696: 8 -> 16 wie Basen */
#define BOT_HMAX 320                /* Hoehenraster hoechstens BOT_HMAX x BOT_HMAX (W663: 256 -> 320, LoC-Karten 280 x 280 in voller 50-m-Aufloesung) */
#define BOT_NAV_MAX 128             /* Passierbarkeitsraster hoechstens BOT_NAV_MAX^2 Felder */
#define BOT_NAV_CELL 50.0           /* Rasterweite (m), waechst bei grossen Karten */
#define BOT_NAV_CLASSES 4           /* Mobilitaetsklassen (Steigung/Watttiefe) */
#define BOT_NONE 0xFFFFu
#define BOT_TICK_S 0.05
#define BOT_DODGE_HMAX 24          /* W690: laengste Pedal-Haltedauer eines Seitenschritts (Ticks) */

/* ------------------------------------------------------------------ Eingabesatz (14 Byte, KENTEUSH29 §2) */
typedef struct bot_cmd { uint8_t b[14]; } bot_cmd;

enum { /* Knopf-Bits (Byte 0..4) */
    BOT_BTN_MAGAZINE = 0, BOT_BTN_LOCK = 1, BOT_BTN_ZOOM_IN = 3, BOT_BTN_EJECT = 4 /* W662: Index 7, B FUN_000B0940 */, BOT_BTN_FIRE_SUB = 5, BOT_BTN_FIRE_MAIN = 6,
    BOT_BTN_SEL_SUB = 7, BOT_BTN_SEL_MAIN = 8, BOT_BTN_CHAFF = 9, BOT_BTN_COMM1 = 10, BOT_BTN_FSS = 14,
    BOT_BTN_OVERRIDE = 15, BOT_BTN_EXTINGUISH = 22, BOT_BTN_MANIP = 23, BOT_BTN_FILTER = 26, BOT_BTN_OXYGEN = 27,
    BOT_BTN_FUEL = 28, BOT_BTN_BUFFER = 29, BOT_BTN_START = 32, BOT_BTN_IGNITION = 33, BOT_BTN_HATCH = 35,
    BOT_BTN_F1 = 37, BOT_BTN_VTLOC = 38, BOT_BTN_TANK = 39
};
/* Die fuenf Kippschalter der Startsequenz (Pegel: Bit gesetzt = oben) in der Reihenfolge von bot_cockpit.sw */
extern const int bot_switch_bits[5];

void bot_cmd_clear(bot_cmd *c);
void bot_cmd_set_button(bot_cmd *c, int bit, int on);
int  bot_cmd_button(const bot_cmd *c, int bit);
void bot_cmd_set_pedals(bot_cmd *c, int left, int mid, int right); /* 0..255: Seitenschritt, Bremse, Gas */
void bot_cmd_set_gear(bot_cmd *c, int gear);  /* -1 = R, 0 = N, 1..5 */
int  bot_cmd_gear(const bot_cmd *c);
void bot_cmd_set_tuner(bot_cmd *c, int raste); /* 0..15 */
void bot_cmd_set_turn(bot_cmd *c, int v);      /* Drehhebel -127..127 */
void bot_cmd_set_aim(bot_cmd *c, int x, int y);/* Zielhebel -127..127 */
uint32_t bot_cmd_hash(uint32_t h, const bot_cmd *c); /* FNV-1a ueber die 14 Byte (Determinismus-Pruefung) */

/* ------------------------------------------------------------------ Weltbild je Tick */
typedef struct bot_vec3 { double x, y, z; } bot_vec3;

enum { BOT_BAL_WARN = 1, BOT_BAL_TIP = 2 }; /* W702: bot_own.balance */

enum { /* bot_world.valid */
    BOT_W_OWN_POS = 1u << 0, BOT_W_OWN_AIM = 1u << 1, BOT_W_OWN_HP = 1u << 2, BOT_W_OWN_ENERGY = 1u << 3,
    BOT_W_OWN_WEAPONS = 1u << 4, BOT_W_OWN_CHAFF = 1u << 5, BOT_W_OWN_LOCK = 1u << 6, BOT_W_OWN_LOCKED_BY = 1u << 7,
    BOT_W_OWN_MISSILE = 1u << 8, BOT_W_OWN_MISSILE_DIST = 1u << 9, BOT_W_OWN_PROBE = 1u << 10,
    BOT_W_OWN_WATER = 1u << 11, BOT_W_OWN_ZONE = 1u << 12, BOT_W_OWN_FIRE = 1u << 13, BOT_W_OWN_FUEL = 1u << 14,
    BOT_W_COCKPIT = 1u << 15, BOT_W_VTS = 1u << 16, BOT_W_VT_AIM = 1u << 17, BOT_W_VT_FIRING = 1u << 18,
    BOT_W_MODE = 1u << 19, BOT_W_BASES = 1u << 20, BOT_W_CONTAINERS = 1u << 21, BOT_W_TIME = 1u << 22,
    BOT_W_OWN_ATTACKER = 1u << 23, BOT_W_OWN_SCOPE = 1u << 24, BOT_W_VT_HP = 1u << 25,
    BOT_W_OWN_LOCKCAND = 1u << 26, /* W663: Lock-Kandidat des Spiels (Objekt im Fadenkreuz) */
    BOT_W_PROJ = 1u << 27,         /* W668: Geschosse im Flug (bot_world.proj) */
    BOT_W_OWN_FSS = 1u << 28,      /* W685: FSS-Zustand (bot_own.fss, fss_avail) */
    BOT_W_OWN_BALANCE = 1u << 29,  /* W702: Gleichgewicht (bot_own.balance: BLNC-Lampe, Kippen) */
    BOT_W_OWN_WRECK = 1u << 30,    /* W691: bot_own.wreck (VT zerstoert, Ausstieg noch moeglich) */
    BOT_W_SIDE_PTS = 1u << 31      /* W691: bot_world.side_pts / bot_own.price (Conquest-Kasse, VT-Preis) */
};

enum { BOT_GOAL_BASE = 0, BOT_GOAL_DROP = 1, BOT_GOAL_SPAWN = 2, BOT_GOAL_POINT = 3 };
enum { BOT_MODE_FFA = 0, BOT_MODE_TEAM = 1, BOT_MODE_CONQUEST = 2, BOT_MODE_CTC = 3 };
enum { BOT_SW_DOWN = 0, BOT_SW_MOVING = 1, BOT_SW_UP = 3, BOT_SW_NEED_DOWN = 4 }; /* Automat +0x220 */

typedef struct bot_wslot {
    uint16_t weapon;   /* Index in bot_map.weapon, BOT_NONE = leer */
    int32_t mag;       /* Schuss im Magazin (Nebenwaffe ohne Magazin: Vorrat) */
    int32_t reserve;   /* volle Reservemagazine */
} bot_wslot;

typedef struct bot_cockpit {
    int stage_req, stage;       /* angefordertes/erreichtes Stadium -1..2 (+0x10/+0x14) */
    int sw[5];                  /* Schalterautomaten BOT_SW_* (Reihenfolge bot_switch_bits) */
    double level[5];            /* Startpegel (+0x140) */
    double level_threshold;     /* Schwelle (+0x1A8) */
    int start_state;            /* Startautomat (+0x118) */
    int running;                /* Cockpit laeuft (+0xC == 3) */
} bot_cockpit;

typedef struct bot_own {        /* eigener VT (nur der aufrufende Bot) */
    bot_vec3 pos, vel;
    double hull_yaw, aim_yaw, aim_pitch;
    double hp, hp_max, energy, energy_max;
    bot_wslot slot[BOT_WSLOTS];
    int active_main, active_sub; /* aktiver Slot 0..2 bzw. 3..5 */
    int switching;               /* Waffenwechsel laeuft */
    int chaff;
    int lock_target;             /* Platz oder -1 */
    int lock_cand;               /* W663: Platz, den ein Lock-Druck jetzt aufschalten wuerde, oder -1 (BOT_W_OWN_LOCKCAND) */
    uint16_t locked_by;          /* Bitmaske der Plaetze, die uns gelockt haben */
    int missile_alarm;           /* echte Raketenwarnung (VT+0x9C Bit 30) */
    double missile_dist;         /* naechste Rakete (m), nur mit BOT_W_OWN_MISSILE_DIST */
    int last_attacker;           /* Platz oder -1 */
    double probe[3];             /* Hindernissonde links/vorn/rechts: freie Strecke (m) */
    int in_water, out_of_zone, on_fire;
    double fuel;                 /* Anteil 0..1 */
    int scope;                   /* Zielfernrohr aktiv */
    int fss, fss_avail;          /* W685: FSS an (Spiel rechnet unter Lock den Vorhalt, VT+0x94 Bit 16) / Cockpit kann FSS (VT+0x868 > 0) */
    int balance;                 /* W702: BOT_BAL_* - Warnlampe BLNC (VT+0x98 Bit 22), VT kippt (Bit 6; der Pilot spuert es); danach Sturz,
                                  * im Spiel 15-18 s bewegungsunfaehig */
    bot_cockpit cockpit;
    int wreck;                   /* W691: VT zerstoert (VT+0x94 Bit 13), noch nicht ausgestiegen (Bit 14) und Ausstieg nicht gesperrt (VT+0x98 Bit 25,
                                  * ~100 Ticks nach der Zerstoerung = KIA) - Fenster fuer den kostenlosen Ausstieg */
    double price;                /* W691: Preis des eigenen VT (VT+0x97C, Conquest-Abzug bei Verlust) */
} bot_own;

typedef struct bot_vt {         /* alle VTs (auch der eigene) */
    int present, alive, side, type; /* type = Index in bot_map.vt */
    bot_vec3 pos, vel;
    double hull_yaw, aim_yaw;
    double hp, hp_max;           /* nur mit BOT_W_VT_HP; Wahrnehmung rundet fuer Gegner grob (Fairness) */
    int firing;                  /* feuert gerade (Muendungsfeuer sichtbar) */
    uint16_t fired_weapon;       /* beobachtete Waffe beim Feuern, BOT_NONE = unbekannt */
    int carrying;                /* traegt Container */
} bot_vt;

typedef struct bot_base {
    bot_vec3 pos; double radius; int owner;
    int gi;                      /* W702: Spiel-Basisindex (Satz-Nr.; lb_world ueberspringt Saetze ohne Objekt) */
    int cap_enemy;               /* W702: hoechster Eroberungsfortschritt gegnerischer Plaetze (0..600, Spielstand wie Kartenanzeige) */
} bot_base;
/* W668: Geschoss im Flug (Geschossliste des Spiels, nur fremde Schuetzen in der Naehe; Reihenfolge wie im Spiel). */
#define BOT_MAX_PROJ 16
typedef struct bot_proj {
    uint32_t id;                 /* Kennung (gleich, solange das Geschoss fliegt; auf allen Clients gleich) */
    bot_vec3 pos, vel;           /* m, m/s */
    double age;                  /* Flugzeit seit dem Abschuss (s) */
    int owner;                   /* Platz des Schuetzen, -1 = unbekannt */
    int target;                  /* Lock-Ziel des Schuetzen beim Abschuss (Platz), -1 = ohne Lock. W727: das Spiel traegt es fuer JEDE Waffe
                                  * ein (FUN_000CCED0 kopiert VT+0x37A in den Feuerauftrag, FUN_000CADE0 nach Geschoss+0x28), nicht nur fuer
                                  * Lenkwaffen - gelenkt ist ein Geschoss nur mit guided */
    uint16_t weapon;             /* W690: Waffe (Index in bot_map.weapon) - was da fliegt, sieht auch ein Mensch; BOT_NONE = unbekannt */
    int guided;                  /* W727: Lenkwaffe (Flugbahntyp 3/8, Geschoss+0x10 = Waffe+0x50) - sie folgt target; 0 = ungelenkt */
} bot_proj;
typedef struct bot_container { bot_vec3 pos; int carrier; } bot_container;

typedef struct bot_world {
    uint32_t valid;
    int mode;
    double time_left;            /* Restzeit (s), < 0 = unbekannt */
    bot_own own;
    bot_vt vt[BOT_MAX_VT];
    int n_bases; bot_base base[BOT_MAX_BASES];
    int n_containers; bot_container container[BOT_MAX_CONTAINERS];
    int n_proj; bot_proj proj[BOT_MAX_PROJ]; /* W668: nur mit BOT_W_PROJ */
    double side_pts[2];          /* W691: Conquest-Punkte je Seite (Kasse; Ausruecken nur, wenn sie den VT-Preis uebersteigt), nur mit BOT_W_SIDE_PTS */
} bot_world;

/* ------------------------------------------------------------------ Karte und Tabellen (einmal je Mission) */
enum { /* bot_map.valid */
    BOT_M_HEIGHT = 1u << 0, BOT_M_WATER = 1u << 1, BOT_M_ZONE = 1u << 2, BOT_M_BUILDINGS = 1u << 3,
    BOT_M_WEAPONS = 1u << 4, BOT_M_VTS = 1u << 5, BOT_M_VMODEL = 1u << 6, BOT_M_GOALS = 1u << 7,
    BOT_M_OCC = 1u << 8, /* W663: Hindernisraster (occ) */
    BOT_M_LAYERS = 1u << 9 /* W698: Boeden uebereinander (onl/ofh/occ1) */
};
enum { /* bot_weapon_data.valid (Zusatzfelder) */
    BOT_WD_PROJ = 1u << 0, BOT_WD_BURST = 1u << 1, BOT_WD_SPREAD = 1u << 2, BOT_WD_INDIRECT = 1u << 3,
    BOT_WD_GUIDED = 1u << 4, BOT_WD_SCOPE = 1u << 5, BOT_WD_STILL = 1u << 6, BOT_WD_MELEE = 1u << 7,
    BOT_WD_AREA = 1u << 8, BOT_WD_GRAVITY = 1u << 9, BOT_WD_ENERGY = 1u << 10, BOT_WD_TRAJ = 1u << 11
};
enum { /* bot_vt_data.valid (Zusatzfelder) */
    BOT_VD_ACCEL = 1u << 0, BOT_VD_ARM = 1u << 1, BOT_VD_CLIMB = 1u << 2, BOT_VD_FORD = 1u << 3,
    BOT_VD_DODGE = 1u << 4, BOT_VD_GEN = 1u << 5, BOT_VD_ALLOWED = 1u << 6, BOT_VD_ROLE = 1u << 7,
    BOT_VD_RADIUS = 1u << 8, BOT_VD_HALFW = 1u << 9 /* W698 */, BOT_VD_LOCKR = 1u << 10 /* W717 */, BOT_VD_GEO = 1u << 11 /* W719 */
};

typedef struct bot_weapon_data {
    uint32_t valid;
    int is_sub;                  /* 0 Haupt, 1 Neben, 2 Chaff */
    double r_min, r_max;         /* Reichweite (m) */
    double v_proj;               /* Projektilgeschwindigkeit (m/s) */
    double damage;               /* Schaden je Projektil */
    int mag, mags;               /* Schuss je Magazin, Magazine gesamt (1 = kein Reserve) */
    /* Zusatzfelder (valid-Bits) */
    int proj_per_shot, shots_per_burst, burst_ticks, pause_ticks;
    double spread_deg;           /* Streuung (Halbwinkel, Grad) */
    double gravity;              /* m/s^2 */
    int traj;                    /* Flugbahntyp +0x50 */
    int indirect, guided, needs_scope, needs_still, melee, area;
    double area_radius;
    double energy_req;           /* noetige Energiereserve (Anteil 0..1) */
} bot_weapon_data;

typedef struct bot_vt_data {
    uint32_t valid;
    double v_max;                /* m/s */
    double hp;
    double turn_rate;            /* Rumpf rad/s */
    int role;                    /* Rollen-Byte (0 Artillerie, 2/3 Assault, 4 Kampf, 5 Unterstuetzung, 6 Basis,
                                    7 leichter Angriff, 8 Aufklaerer, 9 Scharfschuetze), -1 = keins */
    double accel;                /* m/s^2 */
    double arm_range, arm_rate;  /* Waffenarm: Schwenkbereich je Seite (rad), Rate (rad/s) */
    double climb;                /* hoechste Steigung (dy/dx) */
    double ford_depth;           /* befahrbare Wassertiefe (m) */
    double dodge_cost;           /* Energieanteil je Seitenschritt */
    int gen;                     /* Cockpit-Generation 1..3 */
    uint64_t allowed;            /* erlaubte Waffen (Bit i = bot_map.weapon[i]) */
    double radius;               /* Trefferradius/Abstand (m) */
    double half_w;               /* W698: halbe Rumpfbreite (m) fuer Gaenge/Kurven, mit BOT_VD_HALFW */
    double lock_r;               /* W717: Lock-Radius dieses Typs als Ziel (m, Spieltabelle), mit BOT_VD_LOCKR */
    /* W719 Zielgeometrie (m ueber dem Objektursprung = Boden), mit BOT_VD_GEO: Augenknoten (Ursprung des Fadenkreuz-Strahls, Lock-Kandidat
     * und Sichtlinie des Spiels), Zielknoten (Mitte der Lock-Kugel als Ziel; Haltepunkt), Abschusspunkt Haupt-/Nebenwaffe (freies Feuer) */
    double eye_h, aim_h, muzzle_h[2];
} bot_vt_data;

typedef struct bot_vehicle_model { /* Eingabe -> Bewegung (Platzhalter; W660 misst, W662 traegt ein) */
    int pedal_max;               /* Pedal voll (255) */
    int pedal_dead;              /* Pedal-Totzone */
    double gear_speed[7];        /* Zielgeschwindigkeit je Gang (R, N, 1..5) als Anteil v_max */
    int lever_max;               /* Hebel voll (127) */
    double lever_dead;           /* Totzone Drehhebel (25.6) */
    double turn_full;            /* Anteil der VT-Drehrate bei vollem Drehhebel */
    double aim_x_per_unit;       /* Waffenarm-Gier je Zielhebel-Einheit (rad, Vorzeichen nach Bot-Konvention) */
    double aim_y_per_unit;       /* Waffenarm-Nick (Hoehenwinkel, oben positiv) je Hebeleinheit; Vorzeichen = Hebelrichtung (LoC negativ, W717) */
    double aim_gain_x, aim_gain_y; /* Nachfuehr-Faktoren (loc_aim_law: 0.2387 / 0.6366) */
    double arm_pitch_rate;       /* rad/Tick (0.05236) */
    int dodge_prep_ticks, dodge_ticks;
    double dodge_speed;          /* m/s quer */
    double dodge_reserve_min;    /* Anteil (0.40) */
    double dodge_cost_tick;      /* Energie je Tick (0.5) */
    double dodge_lat[BOT_DODGE_HMAX + 1]; /* W690: Querweg (m) nach h Ticks Pedal (gesamt, mit Nachlauf), [0] = 0 */
    double dodge_coast;          /* W690: Bewegung endet prep + coast x (h - prep) Ticks nach dem Druck (Spiel 2, Ersatzwelt 1) */
    int dodge_end_max;           /* W690: ... hoechstens nach so vielen Ticks (voller Schritt) */
    int weapon_switch_ticks;     /* Wechsel startet so viele Ticks nach dem letzten Druck (30) */
    int reload_ticks;            /* Magazinwechsel */
    double lock_range, lock_cone;/* Lock-On: Reichweite (m), Kegel-Halbwinkel zur Sicht (rad) */
    double lock_lead;            /* Vorhalt-Anteil, den das Spiel bei Lock selbst gibt (0..1) */
    double weapon_height, target_height; /* Sichtlinie: Waffe ~14 m, Ziel ~9 m ueber Boden - W719: nur noch Vorgabe fuer VT-Typen ohne BOT_VD_GEO */
    double view_range;           /* Sichtweite fuer Team-Weltbild (m) */
    int hatch_ticks;             /* Lukendruck halten (Ticks) */
    double turn_sign;            /* W662: Vorzeichen Drehhebel -> Gier (+1 = positiver Hebel dreht zu +Gier; LoC: -1) */
    int water_gear_max;          /* W663: hoechster Gang, der im Wasser vorankommt (LoC gemessen: 3; 4./5. = 0 m/s) */
    double steep_slope;          /* W663: ab dieser Steigung bergauf ... */
    int steep_gear_max;          /* ... hoechstens dieser Gang (LoC: 0,35 -> 2.) */
    double deep_depth;           /* W663: ab dieser Wassertiefe ... */
    int deep_gear_max;           /* ... hoechstens dieser Gang (LoC: 6 m -> 2.; leichte VTs standen in 9 m im 3. Gang) */
    int lock_fire;               /* W663: 1 = Direktfeuer nur mit Lock (LoC gemessen: frei 1/186 Treffer, Lock 47/143), 0 = frei nach Modell */
    /* W702 Gleichgewicht: voller Drehhebel bei hohem Tempo laesst den VT kippen (Lampe BLNC, dann Sturz, 15-18 s bewegungsunfaehig).
     * Erlaubter Hebelanteil L(v) = 1 bis bal_v0, linear auf bal_lever_hi bei bal_v1, darueber bal_lever_hi; bal_v1 <= bal_v0 = aus */
    double bal_v0, bal_v1, bal_lever_hi;
} bot_vehicle_model;

typedef struct bot_building { double cx, cz, hx, hz, yaw, height; } bot_building; /* Quader: Mitte, Halbmasse */

/* Faehigkeitswerte (LOC_BOTS_VERHALTEN.md §2.1/§3.1), berechnet in bot_mission_init */
enum { BOT_WC_NONE, BOT_WC_CANNON, BOT_WC_ASSAULT, BOT_WC_MG, BOT_WC_SNIPER, BOT_WC_GUIDED, BOT_WC_ROCKET,
       BOT_WC_SALVO, BOT_WC_MLR, BOT_WC_ARTY, BOT_WC_MELEE, BOT_WC_GAUSS, BOT_WC_RAIL, BOT_WC_FLAME, BOT_WC_MINE,
       BOT_WC_GRENADE, BOT_WC_MARKER, BOT_WC_CHAFF, BOT_WC_COUNT };
enum { BOT_AT_SCOUT, BOT_AT_LIGHT, BOT_AT_BASIC, BOT_AT_MEDIUM, BOT_AT_MELEE, BOT_AT_ASSAULT, BOT_AT_SNIPER,
       BOT_AT_SUPPORT, BOT_AT_FORTRESS, BOT_AT_COUNT };

typedef struct bot_weapon_caps {
    int cls;                     /* BOT_WC_* (nur Hinweis) */
    double r_min, r_max, r_eff, v_proj, spread;
    double dps, burst_dmg, dmg_per_round, ammo_total;
    double cycle_s;              /* Salvenzyklus (s) */
    double cost;                 /* 0..1: wie teuer ein Schuss ist */
    int guided, indirect, needs_scope, needs_still, melee, area, usable;
    double energy_req, gravity, area_radius;
    double max_pitch;            /* hoechste Elevation ueber den Zielhebel (Steilfeuer darueber nur mit Lock) */
} bot_weapon_caps;

typedef struct bot_vt_caps {
    int archetype;               /* BOT_AT_* (nur Hinweis) */
    double v_max, accel, turn_rate, arm_range, arm_rate, track_rate, blind_half, hp, climb, ford, dodge_cost,
           radius;
    int role, gen, mclass;       /* Mobilitaetsklasse 0..BOT_NAV_CLASSES-1 */
    double prior_dps, prior_reff, prior_rmax; /* Vorannahme ueber Gegner-Waffen (Fairness §6) */
    double half_w;               /* W698: halbe Rumpfbreite (m) - Gaenge, Kurven, Innenkurve */
    double lock_r;               /* W717: Lock-Radius als Ziel (m), 0 = unbekannt (Kegel geschaetzt) */
    double eye_h, aim_h, muzzle_h[2]; /* W719: Augen-/Zielknoten, Abschuss Haupt/Neben (m ueber Ursprung); ohne Daten vm.weapon_height/target_height */
} bot_vt_caps;

#define BOT_OCC_MAX 800
#define BOT_OCC_DECK 1
#define BOT_LAY_STEP 6.0   /* W698: hoechster Bodensprung je Nachbarzelle (m), darueber Absatz (Rampen 50 m auf ~150 m: ~3,5 m je 10 m) */
#define BOT_RG_MAX 32000           /* W698: Bereiche des Grobplans */
#define BOT_RG_EMAX 192000         /* W698: Kanten (beide Richtungen) */

typedef struct bot_map {
    uint32_t valid;
    /* Hoehenraster: Zelle (i, j) liegt bei x = h_x0 + i*h_cell, z = h_z0 + j*h_cell; height[j*hw + i] */
    int hw, hh;
    double h_cell, h_x0, h_z0;
    float height[BOT_HMAX * BOT_HMAX];
    double water_level;          /* Wasserspiegel (m), nur mit BOT_M_WATER */
    double ford_in, climb_in;    /* W663: Watttiefe (m) / Steigung fuer alle VTs vorgeben (Labor, gemessen), 0 = Daten/Standard */
    double zone_x0, zone_z0, zone_x1, zone_z1; /* Spielzone (Rechteck), nur mit BOT_M_ZONE */
    int n_buildings; bot_building building[BOT_MAX_BUILDINGS];
    /* W663 Hindernisraster (nur mit BOT_M_OCC): Zelle (i, j) deckt x in [o_x0 + i*o_cell, +o_cell), z entsprechend;
     * occ[j*ow + i]: 0 frei, BOT_OCC_DECK befahrbare Flaeche ueber Wasser/Boden (Bruecke, Platte), sonst Hoehe des
     * Hindernisses ueber dem Boden in m (2..255). Quelle W662/loc_bot.c: Kollision des Spiels, senkrecht abgetastet. */
    int ow, oh;
    double o_cell, o_x0, o_z0;
    uint8_t occ[BOT_OCC_MAX * BOT_OCC_MAX];
    uint8_t oclr[BOT_OCC_MAX * BOT_OCC_MAX]; /* berechnet (bot_fine_build): Freiraum je Zelle in m bis zum naechsten Hindernis, max 250 */
    int n_weapons; bot_weapon_data weapon[BOT_MAX_WEAPONS];
    int n_vts; bot_vt_data vt[BOT_MAX_VT_TYPES];
    bot_vehicle_model vm;
    int n_goals; bot_vec3 goal[BOT_MAX_GOALS];
    int goal_kind[BOT_MAX_GOALS];  /* BOT_GOAL_* */
    int goal_side[BOT_MAX_GOALS];  /* Seite (Abgabe/Spawn) oder -1 */

    /* ---- berechnet von bot_mission_init (nicht von Hand fuellen) ---- */
    int ready;
    uint32_t seed;
    bot_weapon_caps wcaps[BOT_MAX_WEAPONS];
    bot_vt_caps vcaps[BOT_MAX_VT_TYPES];
    double cls_climb[BOT_NAV_CLASSES], cls_ford[BOT_NAV_CLASSES];
    int nw, nh;
    double n_cell, n_x0, n_z0;
    uint8_t pass[BOT_NAV_CLASSES][BOT_NAV_MAX * BOT_NAV_MAX];   /* Wegkosten 1..254, 255 gesperrt */
    uint8_t bld[BOT_NAV_MAX * BOT_NAV_MAX];                     /* Gebaeude im Feld (Anzahl, max 255) */
    double nrep[BOT_NAV_MAX * BOT_NAV_MAX][2];                  /* W696: Wegpunkt des Felds (x, z): Mitte, oder - liegt sie im Hindernis - die
                                                                 * naechste Zelle mit VT-Freiraum (Tunnel/Gassen); bot_nav_center */
    double bld_cs[BOT_MAX_BUILDINGS][2];                        /* cos/sin der Gebaeude-Gier */
    double bld_r[BOT_MAX_BUILDINGS];                            /* Umkreis */
    uint16_t dist[BOT_NAV_CLASSES][BOT_MAX_GOALS][BOT_NAV_MAX * BOT_NAV_MAX]; /* Distanzfeld (Kosten), 0xFFFF fern */
    int32_t nav_heap[BOT_NAV_MAX * BOT_NAV_MAX], nav_hpos[BOT_NAV_MAX * BOT_NAV_MAX]; /* nur bot_mission_init */
    /* ---- W698 Ebenen (Eingabe, nur mit BOT_M_LAYERS - Karten mit Boeden uebereinander): je Hindernisraster-Zelle bis zu zwei Boeden,
     * Lage 0 = unterer bzw. einziger, 1 = oberer (Galerie/Bruecke ueber einer Halle). onl = Zahl der Boeden (0 = kein Boden: Fels),
     * Bodenhoehe ofh_y0 + ofh[l] (m, Schritt 1 m), occ1 wie occ fuer die obere Lage (Waende dort). Ohne BOT_M_LAYERS eine Lage. */
    uint8_t onl[BOT_OCC_MAX * BOT_OCC_MAX];
    uint8_t ofh[2][BOT_OCC_MAX * BOT_OCC_MAX];
    double ofh_y0;
    uint8_t occ1[BOT_OCC_MAX * BOT_OCC_MAX];
    /* ---- W698 berechnet (bot_fine_build / bot_nav_build, mit BOT_M_OCC): Freiraum der oberen Lage; Bereichsgraph fuer die Grobplanung -
     * Bereich = zusammenhaengende befahrbare Feinzellen (Freiraum fuer einen VT, gleiche Ebene) eines Grobfelds, Kanten zwischen Bereichen
     * benachbarter Felder nur, wo befahrbare Feinzellen aneinanderstossen (geschlossene Tueren, Waende im Feld, Ebenen ohne Rampe trennen) */
    uint8_t oclr1[BOT_OCC_MAX * BOT_OCC_MAX];
    uint16_t rid[2][BOT_OCC_MAX * BOT_OCC_MAX];             /* Bereich je Zelle und Lage, BOT_NONE = nicht befahrbar */
    int n_rg, n_rge;
    int16_t rg_p[BOT_RG_MAX][2];                            /* Wegpunkt des Bereichs (x, z in m): Zelle mit dem meisten Freiraum */
    uint8_t rg_l[BOT_RG_MAX];                               /* Lage */
    uint16_t rg_cell[BOT_RG_MAX];                           /* Grobfeld (j * nw + i) */
    int32_t rg_e0[BOT_RG_MAX + 1];                          /* Kanten von Bereich r: rg_adj[rg_e0[r] .. rg_e0[r + 1] - 1] */
    uint16_t rg_adj[BOT_RG_EMAX];
    uint8_t gpass[BOT_NAV_CLASSES][BOT_NAV_MAX * BOT_NAV_MAX]; /* W698: Wegkosten wie pass, ohne Bebauungszuschlag (Bereichsgraph: Enge kennt der
                                                                * Freiraum), 255 gesperrt */
} bot_map;

/* ------------------------------------------------------------------ Profil (Schwierigkeit als Daten) */
typedef struct bot_profile {
    char name[16];
    double reaction_s;           /* Reaktionszeit auf neue Ziele/Bedrohungen */
    double aim_spread;           /* eigene Zielstreuung (rad) beim Handzielen */
    double turn_frac;            /* genutzter Anteil der Drehrate */
    double fire_threshold;       /* Mindest-Trefferchance zum Feuern */
    double ammo_discipline;      /* 0..1: wie stark Knappheit die Schwelle hebt, Salvenlaenge */
    double evade_reaction_s;     /* Reaktion bis zum Ausweichen */
    double evade_prob;           /* Wahrscheinlichkeit, ueberhaupt auszuweichen */
    double evade_timing;         /* 0 = zu frueh/zufaellig .. 1 = kurz vor dem Einschlag */
    double energy_discipline;    /* Anteil Reserve, der fuer den naechsten Seitenschritt bleibt */
    double retreat_hp;           /* Rueckzugsschwelle (LP-Anteil) */
    double w_flank, w_cover, w_target; /* Taktik-Gewichte */
    double w_aggression;         /* Gewicht eigener Schaden gegen erlittenen */
    double lead;                 /* Vorhalt-Qualitaet 0..1 */
    int max_gear;                /* hoechster Gang 1..5 */
    int model;                   /* Gefechtsmodell: 0 einfach, 1 voll, 2 voll + Vorhalt/Gegnerdrehung */
    double eject_hp;             /* W691: Ausstieg VOR der Zerstoerung nur bewegungsunfaehig (gekippt) unter Beschuss unter diesem LP-Anteil, 0 = nie
                                  * (W662 stieg bei jedem VT unter 15 % LP aus - gleicher Preis/Tod wie die Zerstoerung, nur der VT war weg) */
    uint32_t feat;               /* W663: Verhaltensbausteine BOT_F_* (Labor-A/B schaltet einzelne fuer eine Seite ab) */
    double arm_track;            /* W699: Anteil der Arm-Ablage, den die Vorsteuerung je Tick schliessen will (0 = Hebel direkt aufs Soll) */
    double w_team;               /* W691: Gewicht der Teamtaktik (gemeinsames Lagebild: Fokus, Kreuzfeuer, Flanke zu zweit, Zusammenhalt, Rueckzug decken) */
    double dodge_margin;         /* W691: Querweg-Reserve (m) ueber den Trefferradius beim Seitenschritt (knapp = gerade aus der Bahn) */
    double jitter;               /* W691: menschliche Streuung von Reaktion und Pedal-Haltedauer (0 = framegenau, 1 = wie bisher) */
    double w_pos;                /* W723: Stellungsguete 0..1 - Sichtlinien der weiteren Gegner zur Stellung (allein am Ziel), Kreisen zur Flanke,
                                  * Rueckzug in Deckung vor allen (Ueberzahl, Munition), Fokusziel staerker halten */
} bot_profile;
#define BOT_F_ALL 0xFFFFFFFFu
#define BOT_F_LOCKFIRE (1u << 0) /* W663: Lock-Kandidat nutzen, Direktfeuer nur mit Lock (wenn vm.lock_fire) */
#define BOT_F_AIMGATE (1u << 1)  /* W663: freies Feuer nur, wenn der Arm tatsaechlich auf dem Haltepunkt steht */
#define BOT_F_AIMLOOP (1u << 2)  /* W663: Zielregelkreis; W699: Hebel-Vorsteuerung ueber das Armgesetz (arm_track) */
#define BOT_F_FSS (1u << 5)      /* W685: FSS nutzen (Vorhalt des Spiels unter Lock) - Rekrut nicht */
#define BOT_F_CONVOY (1u << 4)   /* W663: Kolonne - Verbuendeten in der eigenen Fahrspur folgen bzw. Vorfahrt nach Lage (statt Warten nach Platz) */
#define BOT_F_HUMANDODGE (1u << 6) /* W690: Seitenschritt auch nach Treffern ohne erkannte Bedrohung (menschliche Gewohnheit; nur Referenz) */
#define BOT_F_LEADFREE (1u << 3) /* W663: gegen querfahrende Ziele (Vorhalt > 4 m) frei mit eigenem Vorhalt statt Lock (Lock zielt ohne Vorhalt) */
#define BOT_F_ACETAC (1u << 7)   /* W699: Ass-Taktikbausteine von Gefechtsmodell 2 (Lagebild, Buendeln, Schwaechen voll, Weben, Rumpf) */
#define BOT_F_TEAM (1u << 8)     /* W691: Teamtaktik aus dem gemeinsamen Lagebild (bot_team.c; Labor-A/B schaltet sie fuer eine Seite ab) */
/* W723 Stellungsguete (wirken nur mit Profil w_pos > 0; Labor-A/B je Baustein) */
#define BOT_F_POSLOS (1u << 9)   /* W723: Stellungswahl allein am Ziel - weitere Gegner zaehlen nur, wenn sie die Stellung sehen */
#define BOT_F_FLANKWV (1u << 10) /* W723: Gefechtsbewegung flacher zum Ziel und zur Flanke (Kreisen) */
#define BOT_F_FOCUS (1u << 11)   /* W723: Fokusziel des Teams staerker halten (x w_pos; Zielwahl nach Gefahr/Schwaeche: W685/W690/W691) */
#define BOT_F_RETREAT (1u << 12) /* W723: Rueckzug bei Ueberzahl/Munition, Deckung auch vor den uebrigen Gegnern */

/* W690: BOT_PROFILE_REF = menschenaehnlicher Referenz-Gegner (nur Labor/DIAG, nicht in der Lobby): faehrt wie ein geuebter Spieler -
 * immer Lock und FSS, schiesst grosszuegig, weicht Raketen mit menschlicher Reaktion aus und tritt nach Treffern zur Seite, Gang 5,
 * volles Gefechtsmodell ohne die Ass-Merkmale. Massstab fuer "Ass schlaegt gute Menschen" (LOC_BOT_AI §13). */
/* W691: BOT_PROFILE_GODLIKE = 4. Stufe (Lobby/Launcher/Bot-Liste): Reflexe am Spiellimit (framegenau), knappe Teil-Seitenschritte nur gegen
 * echte Treffer, volle Team- und Ass-Taktik. Fair wie alle Stufen: nur Beobachtbares (Team-Sicht), keine verborgenen Infos.
 * Die Referenz (nur Labor) liegt dahinter. */
enum { BOT_PROFILE_RECRUIT = 0, BOT_PROFILE_VETERAN = 1, BOT_PROFILE_ACE = 2, BOT_PROFILE_GODLIKE = 3, BOT_PROFILE_REF = 4,
       BOT_PROFILE_LOBBY_N = 4, BOT_PROFILE_COUNT = 5 };
const bot_profile *bot_profile_builtin(int level);

/* ------------------------------------------------------------------ Zustand je Bot (Block ohne Zeiger) */
enum { BOT_INT_IDLE, BOT_INT_ATTACK, BOT_INT_FLANK, BOT_INT_COVER, BOT_INT_RETREAT, BOT_INT_ESCORT, BOT_INT_BASE,
       BOT_INT_CONTAINER, BOT_INT_ARTY, BOT_INT_SNIPE, BOT_INT_SEARCH, BOT_INT_COUNT };

#define BOT_PATH_MAX 16
#define BOT_LEARN_MAX 64
#define BOT_LEARN_R 8.0
#define BOT_POSHIST 6
#define BOT_FINE_MAX 12          /* W663: Wegpunkte des Feinplaners */

/* W685: Feuerlage je Tick - Haltegruende 0..BOT_HOLD_N-1 wie BOT_HOLD_*, dazu: */
enum { BOT_FS_NOTGT = 12, BOT_FS_REACT, BOT_FS_BURST, BOT_FS_FIRE, BOT_FS_NOWPN, BOT_FS_COUNT };
typedef struct bot_counters {    /* nur Zaehler (keine Saetze) */
    uint32_t ticks, shots_main, shots_sub, stuck, unstuck, replans, evades, chaff, switches, flanks, locks,
             holds_fire, relocations, missiles_spent, ejects; /* W691: ejects = Ausstiege vor der Zerstoerung */
    uint32_t threats, dodges_proj; /* W668: anfliegende Geschosse (je Geschoss einmal) / Ausweichen davor (Seitenschritt, Tempo) */
    uint32_t hold_why[12];      /* W663: Ticks ohne Abzug je Grund (BOT_HOLD_*, je Waffe/Aufruf) */
    uint32_t fstate[BOT_FS_COUNT]; /* W685: Feuerlage je Lebens-Tick, genau ein Eintrag (BOT_FS_*; Hauptwaffe zuerst) */
    uint32_t range_int[12];      /* W685: Ticks "reichweite" je Absicht (BOT_INT_*) */
    uint32_t fss_ticks, fss_press; /* W685: Lebens-Ticks mit FSS an / FSS-Knopfdruecke */
    uint32_t range_band[4];      /* W685: Ticks "reichweite" nach Distanz/r_max: < 1,5 / < 3 / >= 3 / unter r_min */
    uint32_t dodges_blind;       /* W690: Seitenschritte ohne erkannte Bedrohung (LP-Verlust, nur ohne Geschossliste) - Ziel ~0 */
    uint32_t dodge_swap, dodge_blocked; /* W690: Seite gewechselt (Wand/Wasser auf der Wunschseite) / Schritt unterlassen (kein Platz) */
    uint32_t contact;            /* W690: Lebens-Ticks mit sichtbarem Ziel in Reichweite einer Waffe (Kontakt-Zeit) */
    uint32_t stuck_ticks;        /* W690: Ticks in einer Befreiungsphase (rueckwaerts/seitlich/aus dem Wasser) */
    uint32_t weak_pick;          /* W690: Zielwahl durch eine Schwaeche entschieden (beschaedigt, Ruecken, Wasser, abgelenkt) */
    uint32_t park_wait, park_out; /* W690: Ausparken - Ticks gewartet (ineinander, kleinerer Platz zuerst) / gerade herausgefahren */
    uint32_t dodge_steer, dodge_speed; /* W690: aus der Bahn gelenkt (ohne Energie) / ueber das Tempo (Gas/Bremse) ausgewichen */
    uint32_t dodge_hold;         /* W690: Summe Pedal-Haltedauer der Seitenschritte (Ticks) - Mittel je Schritt = Teil-Dodge */
    uint32_t dodge_ok, dodge_saved; /* W690: Seitenschritte ohne Treffer danach / Summe Schaden der so verfehlten Geschosse */
    uint32_t thr_n, thr_en;      /* W690: Bedrohungen mit Energiewert / Summe Energieanteil x 1000 beim Erkennen */
    uint32_t first_sum, first_n; /* W696: Ticks vom Loslaufen bis zum ersten Kontakt je Leben (Summe) / Leben mit Kontakt */
    uint32_t fine_keep;          /* W696: Feinplaner behielt den alten Weg statt Gegenrichtung (Wegtreue) */
    uint32_t post_contact;       /* W696: Lebens-Ticks nach dem ersten Kontakt (Bezug fuer "Kontakt nach Erstkontakt") */
    uint32_t spin;               /* W696: Ticks, in denen der Bot fahren will, aber steht und dreht (Drehen auf der Stelle) */
    uint32_t goal_osc;           /* W696: Bewegungsziel springt > 120 m weg und binnen 5 s zurueck (Pendeln zwischen Zielen) */
    uint32_t weave;              /* W696: Ticks Gefechtsbewegung (vor/zurueck im Winkel zum Ziel statt Stillstand) */
    uint32_t arm_on, arm_n;      /* W699: Ticks mit eigenem Zielen (Vorsteuerung) / davon Arm < 0,03 rad am Soll */
    uint32_t front_ticks;        /* W699: Ticks Vorruecken ins Mittelfeld (Conquest ohne Ziel) */
    uint32_t arm_why[4];         /* W699: Haltegrund arm aufgeschluesselt: Soll ausserhalb des Armbereichs / Rumpf dreht (> 0,01 rad/Tick) /
                                  * Zielwechsel oder Ziel neu (< 1 s) / Rest (Arm naehert sich) */
    uint32_t bal_ticks;          /* W702: Ticks mit Lampe BLNC oder Kippen (Gleichgewicht, Pilot nimmt Hebel/Tempo zurueck) */
    uint32_t dodge_skip;         /* W691: Geschosse auf Trefferkurs-Naehe, die nach der Bahn mit Reserve vorbeigehen -> kein Schritt (Dodge-Oekonomie) */
    uint32_t fire_ticks, focus_ticks, cross_ticks; /* W691: Abzug-Ticks auf ein Ziel / davon auf das Team-Fokusziel / davon im Kreuzfeuer (ein Verbuendeter
                                  * bindet dasselbe Ziel aus >= 45 Grad anderer Richtung) */
    uint32_t cohes;              /* W691: Ticks Zusammenhalt (Spitzenreiter nimmt Tempo heraus, bis die Gruppe aufschliesst) */
    uint32_t team_pick, protect_pick, pair_flank; /* W691: Zielwahl durch Fokus / durch Schutz eines angeschlagenen Verbuendeten; Flanke mit bindendem Partner */
    uint32_t eject_wreck, eject_kia; /* W691: Ausstiege nach der Zerstoerung (kostenlos) / Fenster verpasst (Rekrut zu spaet) */
    uint32_t eject_tip, eject_stuck; /* W691: davon (vor der Zerstoerung) gekippt unter Beschuss / lange festgefahren ohne Aussicht */
    uint32_t face_rev;           /* W719: Ticks rueckwaerts zum nahen Stellungsziel, damit das Ziel im Armbereich bleibt */
    uint32_t pos_n, pos_seen, pos_hid; /* W723: Taktik-Takte im Gefecht (Ziel sichtbar in Reichweite) / Summe der Gegner mit Sicht auf mich /
                                  * Takte, in denen die gewaehlte Stellung vor einem weiteren Gegner in Reichweite verdeckt ist */
    uint32_t ret_cover, ret_open, ret_outnum, ret_ammo; /* W723: Rueckzuege in Deckung / ins Freie; ausgeloest durch Ueberzahl / Munition */
    uint32_t weave_flank;        /* W723: Ticks Gefechtsbewegung zur Flanke des Ziels (Kreisen) */
    uint32_t chaff_proj, chaff_alarm, chaff_unguided; /* W727 (#224): Chaff gegen eine Lenkwaffe auf mich (Geschossliste) / ueber die Raketenwarnung
                                  * (nur ohne Liste) / unterlassen: ungelenktes Geschoss unter Lock auf mich (so oft warf die alte Regel) */
    uint32_t rsp_lives, rsp_early, rsp_avoid, rsp_team, rsp_hold, rsp_hold_ticks; /* W727 (#223): Leben / frueher Tod an der Ausrueck-Basis
                                  * (<= BOT_RSP_EARLY_S, <= BOT_RSP_EARLY_M) / Wahl wich einer gemiedenen Basis aus / Wahl wich wegen Team-Sicht aus /
                                  * STANDBY-Phasen mit Warten (keine Alternative) / Ticks gewartet */
    uint32_t rsp_start_sum, rsp_start_n, rsp_d40_sum, rsp_d40_n; /* W727: Ticks Ausruecken -> Cockpit laeuft (Startsequenz, stehend) / Leben;
                                  * Abstand (m) zum Ausrueckpunkt BOT_RSP_EARLY_S nach dem Ausruecken / Leben, die so lange dauerten */
} bot_counters;
enum { BOT_HOLD_UNSEEN, BOT_HOLD_FRIEND, BOT_HOLD_SCOPE, BOT_HOLD_MOVING, BOT_HOLD_ENERGY, BOT_HOLD_NOLOCK, BOT_HOLD_WORTH,
       BOT_HOLD_RANGE, BOT_HOLD_PHIT, BOT_HOLD_FLANK, BOT_HOLD_AIM /* W685: Arm noch nicht auf dem Haltepunkt */, BOT_HOLD_N };

typedef struct bot_state {
    uint32_t magic, version;
    int platz, side, vt_type;
    uint32_t seed;
    bot_profile prof;            /* Kopie, damit der Block selbststaendig ist */
    int64_t last_tick;
    bot_cmd last_cmd;
    /* Startsequenz */
    int start_phase, start_wait;
    /* Taktik */
    int intent, target, target_since, next_tactic;
    bot_vec3 goal;               /* Bewegungsziel */
    double goal_face;            /* gewuenschte Rumpfrichtung am Ziel (Gier), > 9 = egal */
    double eng_dist;             /* gewuenschte Gefechtsdistanz */
    int flank_hold;              /* Feuer halten bis zum toten Winkel */
    int flank_hold_ticks, flank_hold_tgt; /* W662: Ticks Feuer gehalten in Reichweite (je Ziel), Grenze BOT_FLANK_HOLD_MAX */
    int flank_prog_tick;         /* W685: letzter Tick, an dem der Winkel zur Nase des Ziels um >= 0,03 rad wuchs */
    double flank_best_phi;       /* W685: groesster Winkel zur Nase des Ziels in diesem Halten (rad) */
    int last_gear;               /* W662: zuletzt gewaehlter Gang (Hysterese 5. Gang) */
    int orbit_side;              /* Kreisbahn: +1/-1, 0 = keine */
    uint16_t known;              /* Gegner bekannt (Team-Weltbild) */
    uint16_t seen;               /* Gegner in eigener Sicht */
    int next_sense;
    bot_vec3 last_seen[BOT_MAX_VT];
    int last_seen_tick[BOT_MAX_VT];
    uint16_t obs_weapon[BOT_MAX_VT];
    double obs_range[BOT_MAX_VT];
    double hp_hist[4]; int hp_hist_tick;
    int react_until;             /* Reaktionsverzug fuer neues Ziel */
    /* Navigation */
    int path_n, path_i, path_tick;
    int16_t path[BOT_PATH_MAX][2];
    bot_vec3 path_goal;
    int learn_n, learn_w;        /* Anzahl, naechster Schreibplatz (Ring) */
    int16_t learn[BOT_LEARN_MAX][2]; /* gelernte Hindernispunkte (x, z in m), Radius BOT_LEARN_R */
    bot_vec3 poshist[BOT_POSHIST]; int poshist_n;
    int unstuck_phase, unstuck_until, unstuck_dir;
    int unstuck_back;            /* W690: Befreien Phase 1 faehrt +1 zurueck (fest vorwaerts), -1 vor (fest beim Zuruecksetzen) */
    double unstuck_yaw;
    int block_ticks;             /* Gas, aber kein Vorankommen (schnelle Erkennung) */
    int turn_since;              /* W668: Tick, seit dem ich im Stand drehen will, -1 = nicht */
    int prog_tick, prog_n;       /* W685: Fortschrittswaechter - Fensterbeginn, Ticks mit Fahrabsicht im Fenster */
    int retreat_until;           /* W685: Rueckzug (unter Beschuss bei wenig LP) bis zu diesem Tick */
    int fss_cool, fss_idle;      /* W685: Sperre nach FSS-Druck (Zustand erst im naechsten Tick), Ticks ohne Ziel */
    bot_vec3 prog_pos;           /* W685: Position zu Fensterbeginn */
    double turn_yaw0;            /* W668: Rumpfgier zu Beginn des Drehens im Stand */
    int park_since;              /* W690: Ausparken - Tick, seit dem ein Verbuendeter zu nah steht, -1 = frei */
    int park_block;              /* W696: Ausparken - Tick, seit dem vorn und hinten versperrt ist (Warten), -1 = nicht */
    double dbg_face, dbg_head, dbg_speed; /* W696 DIAG: Soll-Ausrichtung/-Kurs/-Tempo des letzten Fahrbefehls (nur Spur, ohne Wirkung) */
    int steer_until, steer_dir;  /* W690: Ausweichen durch Lenken bis Tick, Richtung (+1 rechts) */
    int dchk_until;              /* W690: Treffer-Pruefung nach einem Seitenschritt bis Tick (0 = keine) */
    double dchk_hp, dchk_dmg;    /* W690: LP beim Schritt, Schaden des Geschosses */
    int run_since;               /* W663: Tick, seit dem der VT laeuft (gestaffeltes Ausruecken) */
    double run_x, run_z;         /* W690: Lage beim Loslaufen (Startplatz, Ausparken) */
    int first_contact;           /* W696: Tick des ersten Kontakts in diesem Leben, -1 = noch keiner */
    bot_vec3 g_prev, g_prev2;    /* W696: die zwei letzten verschiedenen Bewegungsziele (Pendel-Erkennung) */
    int g_jump_tick;             /* W696: Tick des letzten Zielsprungs */
    int weave_until, weave_dir, weave_side, weave_side_until; /* W696 Gefechtsbewegung: Phase bis Tick, +1 vor / -1 zurueck, Winkelseite, Seitenwechsel */
    int weave_flank;             /* W723: Winkelseite fuehrt zur Flanke des Ziels (Kreisen) */
    int yield_since;             /* W663: Kolonne - Tick, seit dem ich einem stehenden Verbuendeten in meiner Spur Vorfahrt lasse, -1 = nicht */
    int yield_sum;               /* W696: Kolonne - Warteticks seit die Kolonne zuletzt rollte bzw. der Pulk sich aufloeste (Budget 120) */
    int avoid_hold;              /* W696: Warteticks vor einem VT auf dem direkten Kurs seit er zuletzt frei war (Budget 60) */
    int fine_direct;             /* W696: Feinplaner zielt direkt aufs Ziel (1) statt auf den Grobweg (0), mit Hysterese */
    uint32_t base_seen;          /* W696: Conquest - erreichte Basen (Bit je Basis) in diesem Leben; voll -> von vorn */
    double ford_learn;           /* W663: in dieser Wassertiefe festgefahren -> ab hier Wasser meiden (0 = nichts gelernt) */
    int ford_until;              /* W663: gelernte Watttiefe gilt bis zu diesem Tick (verfaellt, falls nur der Weg durchs Wasser bleibt) */
    int fine_n, fine_i, fine_tick; /* W663 Feinplaner (bebautes Gebiet): Wegpunkte (x, z in m) */
    int16_t fine_wp[BOT_FINE_MAX][2];
    bot_vec3 fine_tgt;
    int avoid_side, avoid_until;
    /* Fahrer */
    int lock_press, lock_cool;
    int sel_main_press, sel_sub_press, sel_cool;
    int want_main, want_sub;     /* gewuenschte Slots */
    int trigger_main, trigger_sub, burst_left, burst_pause;
    int scope_press;
    int zig_dir, zig_until;
    /* Ausweichen */
    int evade_phase, evade_until, evade_dir, evade_armed, evade_seen_tick, evade_decided;
    int chaff_cool;
    int alarm_prev;
    /* Munition und Feuer */
    double prev_rounds[BOT_WSLOTS]; /* Bestand im letzten Tick (Schusserkennung) */
    double mission_time0;        /* Restzeit beim ersten Tick */
    int reload_wait, reload_cool;
    double evade_r;              /* Zufall fuer das Timing dieses Alarms */
    double missile_prev, missile_vc; /* letzter Raketenabstand, beobachtete Annaeherung (m/s) */
    uint32_t thr_id, chaff_id;   /* W668: zuletzt gezaehltes Geschoss / Rakete, gegen die schon Chaff ging (Kennung) */
    int thr_speed_until, thr_speed_dir; /* W668: Ausweichen ueber das Tempo (Geschoss von der Seite): bis Tick, +1 Gas / -1 Bremse */
    int expensive_ticks;
    int still_ticks;
    int snipe_shots, snipe_reloc_until, snipe_have, locked_ticks;
    bot_vec3 snipe_spot;
    int arty_fire_until;
    double arty_pitch;
    bot_counters ctr;
    double hull_prev;            /* W699: Rumpf-Gier im letzten Tick (Vorhersage der Rumpfdrehung fuer die Armfuehrung; ersetzt aim_i) */
    int hull_prev_tick;          /* W699: Tick von hull_prev */
    /* W698 Ebenen/Bereichsgraph */
    int path_rg;                 /* 1 = path[] haelt Wegpunkte (x, z in m) aus dem Bereichsgraphen, 0 = Grobfelder (i, j) */
    int8_t path_lay[BOT_PATH_MAX]; /* Lage je Wegpunkt (Bereichsgraph) */
    int lay;                     /* eigene Lage (0/1), aus der Hoehe */
    int fine_tl;                 /* Lage des Feinziels */
    int16_t fine_wy[BOT_FINE_MAX]; /* Bodenhoehe (m) je Feinwegpunkt - Sichtpruefung und Weiterschalten nur auf derselben Ebene */
    int park_dir;                /* Ausparken: gewaehlte Richtung (+1 vor, -1 zurueck, 0 keine) - bleibt, bis sie versperrt ist */
    double prog_yaw;             /* Fortschrittswaechter: Rumpfgier zu Fensterbeginn (Drehen im Stand zaehlt als Fortschritt) */
    int path_part;               /* Bereichsgraph ganz abgesucht, Ziel unerreichbar (Tuer zu): Weg endet am zielnaechsten Bereich, dort warten.
                                  * Fuer die Taktik: Ziel derzeit nicht erreichbar */
    /* W691 Teamtaktik */
    int team_focus;              /* zuletzt berechnetes Fokusziel des Teams (Hysterese, Kennzahl), -1 */
    int team_role;               /* eigene Rolle (BOT_ROLE_* in bot_internal.h) */
    double leash;                /* Tempo-Anteil Zusammenhalt beim Vorruecken (1 = frei) */
    int cohes_ticks;             /* Ticks Zusammenhalt in diesem Leben (Budget) */
    uint32_t skip_id;            /* zuletzt als "geht vorbei" gezaehltes Geschoss */
    int wsel_tick[2];            /* Tick des letzten Waffenwechsels (Haupt/Neben) - 5 s Ruhe */
    int nolock_since, nolock_tgt; /* W717: Beginn des Kontakts ohne Lock auf dieses Ziel (-1 = keiner) - Lock bevorzugt, kein Dauer-Veto */
    int wreck_since;             /* Tick, seit dem der VT zerstoert ist (Ausstiegsfenster), -1 = nicht */
    int eject_until;             /* Ausstieg: Knopf halten bis Tick */
    int stuck_life;              /* Ticks in Befreiungsphasen in diesem Leben (Ausstieg bei Festfahren ohne Aussicht) */
    int dodge_seen[BOT_MAX_VT];  /* je Gegner: Tick des zuletzt gesehenen Seitenschritts (Waffenwahl: weicht Granaten aus) */
    /* W727 (#223) Neustart: eigenes Erleben (frueher Tod an der Ausrueck-Basis) und STANDBY-Plan - Teil des Blocks (Rollback-Schnappschuss) */
    int life_t0;                 /* erster KI-Tick dieses Lebens (= Ausruecken), -1 = noch keiner */
    bot_vec3 life_pos;           /* Lage beim Ausruecken (Ausrueckpunkt: im Spiel fest je Basis und Platz) */
    int life_base;               /* Spiel-Basisindex (bot_base.gi) der Ausrueck-Basis, -1 = keine (Battle Royal, CTC: keine Basenliste) */
    int life_dead;               /* Tod dieses Lebens ist ausgewertet */
    int life_flags;              /* Kennzahlen dieses Lebens schon gezaehlt: Bit 0 Abstand nach BOT_RSP_EARLY_S, Bit 1 Startsequenz */
    int rsp_avoid_until[BOT_MAX_BASES]; /* je Spiel-Basisindex: meiden bis Tick (frueher Tod dort), 0 = nicht */
    int rsp_hot_until;           /* letzter Ausrueckpunkt (rsp_hot_pos) "heiss" bis Tick - auch ohne Basenliste */
    bot_vec3 rsp_hot_pos;
    int rsp_sb_t0;               /* STANDBY: erster Plan-Tick dieser Phase, -1 = noch keine */
    int rsp_hold_until;          /* STANDBY: Bestaetigen fruehestens ab Tick (Warten ohne Alternative), -1 = nicht entschieden */
    int rsp_released;            /* STANDBY: Warten in dieser Phase beendet (kein Hin und Her) */
    int rsp_flags;               /* STANDBY: in dieser Phase schon gezaehlt (Bit 0 gemieden, Bit 1 Team-Sicht, Bit 2 Warten) */
    int rsp_phase;               /* Zahl der STANDBY-Phasen mit Plan (Zufall je Phase) */
} bot_state;

/* ------------------------------------------------------------------ Funktionen */
/* Rechnet Faehigkeitswerte, Passierbarkeit und Distanzfelder (synchron beim Missionsstart). 0 = OK. */
int bot_mission_init(bot_map *map, uint32_t seed);
/* Fuellt bot_vehicle_model mit den Platzhaltern (W662 ueberschreibt mit gemessenen Werten). */
void bot_vehicle_model_defaults(bot_vehicle_model *vm);
void bot_dodge_table_linear(bot_vehicle_model *vm); /* W690: Querweg-Tabelle aus dodge_speed/prep/ticks (Ersatzwelt) */
/* Legt einen Bot an. 0 = OK. */
int bot_init(bot_state *s, const bot_map *map, int platz, int side, const bot_profile *prof, int vt_type,
             uint32_t seed);
/* Ein Tick: genau einmal je (Platz, tick). Wiederholter tick -> gespeicherter Satz. 0 = OK. */
int bot_think(bot_state *s, const bot_world *w, const bot_map *map, int64_t tick, bot_cmd *out);
/* VT-Wahl passend zu einer Rolle (Archetyp BOT_AT_*, -1 = beliebig). Rueckgabe: VT-Typ oder -1. */
int bot_pick_vt(int archetype, const bot_map *map, const bot_profile *prof, uint32_t seed, int platz);
/* W702: Neustart-Basis (STANDBY): Index in w->base der gewuenschten eigenen Basis, -1 = egal (Zeiger des Spiels nehmen) */
int bot_respawn_base(const bot_state *s, const bot_world *w, const bot_map *map);
/* W727 (#223) Neustart: frueher Tod an der Ausrueck-Basis -> Basis meiden; Team-Sicht; Warten ohne Alternative (LOC_BOT_AI §20) */
#define BOT_LIFE_GAP 40            /* Ticks ohne KI-Aufruf = STANDBY dazwischen (Spiel: fruehestes Ausruecken 200 Ticks nach dem Tod) */
#define BOT_RSP_BASE_R 120.0       /* Ausrueck-Basis = naechste Basis in diesem Abstand beim ersten Tick (Spawnkreis 35 m, Modell 0x3BA 52,5 m) */
#define BOT_RSP_EARLY_S 40.0       /* frueher Tod: hoechstens so lange nach dem Ausruecken (s) ... */
#define BOT_RSP_EARLY_M 400.0      /* ... und so nah an der Ausrueck-Basis (m) */
#define BOT_RSP_AVOID_S 180.0      /* so lange wird die Basis danach gemieden (s) */
#define BOT_RSP_TEAM_M 300.0       /* Team-Sicht: ein Verbuendeter sieht einen Gegner so nah an der Basis */
#define BOT_RSP_TEAM_PEN 1500.0    /* ... Aufschlag auf die Wahl (m an Abstand zur Frontmitte) */
#define BOT_RSP_HOLD_MAX_CYC 3     /* Warten ohne Alternative: 1..3 Ausrueck-Zyklen (201 Ticks; Battle Royal: Zufall im 600-Tick-Zyklus) */
/* W727 (#223): Neustart-Plan in STANDBY (nur beim Neustart, je Entnahme hoechstens einmal). *base = Index in w->base der Wunschbasis
 * oder -1 (Zeiger des Spiels). Ab Veteran: Basis nach W702-Regel, frueh verlorene Basis wird BOT_RSP_AVOID_S gemieden, Team-Sicht auf einen
 * Gegner <= BOT_RSP_TEAM_M an der Basis kostet BOT_RSP_TEAM_PEN; ist die gewaehlte Basis heiss und gibt es keine Alternative, wartet der Bot
 * 1..3 Ausrueck-Zyklen (Zufall aus Seed und Phase). Rueckgabe 1 = noch nicht bestaetigen (bzw. Wahl aufheben), 0 = bestaetigen.
 * Rekrut: -1 und 0 (Stufenmerkmal). Nur Weltbild und Bot-Zustand, deterministisch. */
int bot_respawn_plan(bot_state *s, const bot_world *w, const bot_map *map, int64_t tick, int *base);
/* W662: wie bot_pick_vt, nur VT-Typen mit Bit in allow (Bit i = bot_map.vt[i]; z. B. Preisgrenze im Conquest). */
int bot_pick_vt_mask(int archetype, const bot_map *map, const bot_profile *prof, uint32_t seed, int platz,
                     uint64_t allow);
/* W662: Waffensatz passend zum Archetyp des VT aus seinen erlaubten Waffen (LOC_BOTS_VERHALTEN §2/§3): out[0..2]
 * Hauptwaffen, out[3..5] Nebenwaffen (Index in bot_map.weapon, BOT_NONE = leer); n_main/n_sub = hoechstens belegte
 * Slots je Block. Rueckgabe: Zahl der belegten Slots. Nur Klassen/Faehigkeitswerte, keine Waffen-IDs. */
int bot_pick_loadout(const bot_map *map, int vt_type, const bot_profile *prof, uint32_t seed, int platz, int n_main,
                     int n_sub, uint16_t out[BOT_WSLOTS]);
/* Sichtlinie ueber Hoehenraster und Gebaeude (a/b am Boden, ha/hb Hoehe darueber). 1 = frei. */
int bot_los(const bot_map *map, bot_vec3 a, double ha, bot_vec3 b, double hb);
/* W663: Hindernisraster - hoechstes Hindernis (m ueber Boden) in der Scheibe um x/z, 0 = frei; befahrbare Zellen (Bruecke)
 * im Quadrat mit Halbkante r. Ohne BOT_M_OCC 0. */
int bot_occ_max(const bot_map *map, double x, double z, double r);
int bot_occ_deck(const bot_map *map, double x, double z, double r);
/* Kennung aus Code-Stand und Profil (fuer das Hallo-Paket). */
uint32_t bot_version(const bot_profile *prof);

/* Zufall (Hash) und Mathematik (deterministisch, ohne CRT-Transzendenten) */
uint32_t bot_rand(uint32_t seed, int64_t tick, int platz, uint32_t zweck);
double bot_rand01(uint32_t seed, int64_t tick, int platz, uint32_t zweck); /* [0, 1) */
double bot_sin(double x);
double bot_cos(double x);
double bot_atan(double x);
double bot_atan2(double y, double x);
double bot_asin(double x);
double bot_exp(double x);
double bot_wrap(double a);       /* (-pi, pi] */
double bot_hypot2(double x, double z);
double bot_arm_step(double arm, int lever, double per_unit, double gain, double rate); /* W699 bot_pilot.c: Waffenarm-Gesetz, ein Tick */
int bot_arm_lever(double want, double arm, double per_unit, double gain, double rate, int lmax); /* W699: Hebel-Vorsteuerung */
#define BOT_PI 3.14159265358979323846
