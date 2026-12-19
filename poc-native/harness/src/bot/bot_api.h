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
 *  - Gleiche Eingabe -> bitgleiche Ausgabe. bot_state ist ein Block ohne Zeiger (memcpy-faehig, Schnappschuss).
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
#define BOT_DECOY_R 500.0           /* W733: Lenkrakete naeher als dieser Abstand zum Ziel bei aktiver Chaff-Wolke = getaeuscht (Geschoss+0x58 = 50000 cm,
                                     * FUN_000CADE0/FUN_000CBAA0) */
#define BOT_GUIDE_FREE 11           /* W733: Ticks ohne Lenkung nach dem Abschuss (FUN_000CBAA0: Alter < 11) */
#define BOT_GUIDE_RAMP 20           /* W733: Ticks Anlauf der Wenderate danach (x n/20) */
#define BOT_DODGE_HMAX 24          /* W690: laengste Pedal-Haltedauer eines Seitenschritts (Ticks) */

/* ------------------------------------------------------------------ Eingabesatz (14 Byte, KENTEUSH29 §2) */
typedef struct bot_cmd { uint8_t b[14]; } bot_cmd;

enum { /* Knopf-Bits (Byte 0..4) */
    BOT_BTN_MAGAZINE = 0, BOT_BTN_LOCK = 1, BOT_BTN_ZOOM_IN = 3, BOT_BTN_EJECT = 4 /* W662: Index 7, B FUN_000B0940 */, BOT_BTN_FIRE_SUB = 5, BOT_BTN_FIRE_MAIN = 6,
    BOT_BTN_SEL_SUB = 7, BOT_BTN_SEL_MAIN = 8, BOT_BTN_CHAFF = 9, BOT_BTN_COMM1 = 10 /* W731: COMM1..4 = Bits 10..13 */, BOT_BTN_FSS = 14,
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
    double vavg; int vavg_ok;    /* W732: Bodentempo ueber 0,2 s (m/s) fuer den Fahrer - vel je Tick ist verrauscht; 0 = nicht geliefert (Ersatzwelt) */
    double shot_pitch[2];        /* W801: Nick (oben positiv), mit dem die Haupt- [0] / Nebenwaffe [1] jetzt abfeuern wuerde - das Spiel legt das Rohr
                                  * selbst und fuehrt es mit begrenzter Rate nach (nach dem Waffenwechsel aus der Wechselstellung) */
    int shot_pitch_ok;           /* W801: shot_pitch geliefert (0 = Ersatzwelt ohne Rohrmodell) */
    /* W890 Manipulator (KENTEUSH29 §5, FUN_0008EEE0): Knopf 23 schaltet den Betrieb um (VT+0x94 Bit 15), der Arm faehrt aus (VT+0x1B8 1 -> 2); im
     * Betrieb startet die Hauptwaffe (Flanke) bei Arm draussen und freiem Greifer (VT+0x1BC = 0) einen Griff - ein 2-m-Strahl aus der Hand nimmt das
     * getroffene Objekt (Container: Traeger). Spielzustand des VT (in jedem Client gleich). */
    int manip_ok;                /* W890: Manipulator-Zustand geliefert (0 = kein Arm bzw. Ersatzwelt ohne Arm-Modell) */
    int manip_on, arm, grip;     /* W890: Betrieb an / Arm 0 ein, 1 faehrt aus, 2 draussen, 3 faehrt ein / Greifer-Automat (0 bereit) */
    int manip_lamp;              /* W890: Greif-Anzeige des Spiels (FUN_0008E800, VT+0x98 Bit 20/21): 1 = Objekt in Reichweite der Hand, 2 = greifbar */
    double manip_ang;            /* W890: Armwinkel VT+0x1D4 (folgt Rumpf- + Arm-Nick mit 1 Grad je Tick; groesser = Hand tiefer und weiter vorn) */
} bot_own;

typedef struct bot_vt {         /* alle VTs (auch der eigene) */
    int present, alive, side, type; /* type = Index in bot_map.vt */
    bot_vec3 pos, vel;
    double hull_yaw, aim_yaw;
    double hp, hp_max;           /* nur mit BOT_W_VT_HP; Wahrnehmung rundet fuer Gegner grob (Fairness) */
    int firing;                  /* feuert gerade (Muendungsfeuer sichtbar) */
    uint16_t fired_weapon;       /* beobachtete Waffe beim Feuern, BOT_NONE = unbekannt */
    int carrying;                /* traegt Container: 0 nein, sonst Seite des Containers + 1 (W890) */
    int chaff;                   /* W733: sichtbarer Chaff-Schutz, verbleibende Ticks: nach dem Wurf 10 Ticks Flug, dann Wolke 40 Ticks (VT+0x2FC,
                                  * FUN_000D3130) - bis Wurf + 50 bzw. Ende der Wolke; 0 = keiner */
} bot_vt;

typedef struct bot_base {
    bot_vec3 pos; double radius; int owner;
    int gi;                      /* W702: Spiel-Basisindex (Satz-Nr.; lb_world ueberspringt Saetze ohne Objekt) */
    int cap_enemy;               /* W702: hoechster Eroberungsfortschritt gegnerischer Plaetze (0..600, Spielstand wie Kartenanzeige) */
    /* W893 Conquest-Einnahme (FUN_0002BB20, LOC_BOT_AI §48): je Platz Fortschritt +1/Tick (+2 mit Zusatzteil 0x1D) solange der VT lebt und im Radius
     * (3D) steht, sonst 0; beide Seiten im Radius -> Basis neutral, alle Fortschritte 0; eine Seite allein: Basis neutral bis ein Platz 600 erreicht,
     * dann Besitzer = seine Seite. Der Basiswert liegt in der Kasse der Seite, die zuletzt eingenommen hat (holder): Einnahme durch die andere Seite
     * zieht ihn dort ab und schreibt ihn der Einnehmerseite gut. value 0 = kein Wert bekannt (Rollen aus). */
    int value;                   /* W893: Basiswert (Satz +0x34) */
    int holder;                  /* W893: Seite, in deren Kasse der Wert liegt (Satz +0x04: 0/1, sonst -1) */
    double zone_r;               /* W893: Einnahmeradius (Satz +0x08, m, 3D um das Basisobjekt), 0 = unbekannt */
    int cap_own;                 /* W893: hoechster Fortschritt der eigenen Seite (ich eingeschlossen, 0..600) */
    int cap_me;                  /* W893: mein Fortschritt (0..600; > 0 = ich stehe im Radius und nehme ein) */
    int locked;                  /* W893: Basis nicht einnehmbar (Satz +0x38 Bit 0) */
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
/* W890 (#264) Capture the Container (FUN_00017E00): je Seite ein Container an ihrer Heimatbasis. Ein VT nimmt ihn beim Beruehren auf; gewertet wird
 * der GEGNERISCHE Container innerhalb 50 m (3D) einer Basis der eigenen Seite (zone), nur solange der eigene nicht beim Gegner ist. Die Wertung
 * senkt den Bestand der Container-Seite (stock) und setzt ihn heim; liegengelassen kehrt er nach 2400 Ticks heim. */
#define BOT_CTC_ZONES 8
typedef struct bot_container {
    bot_vec3 pos; int carrier;   /* Lage (m), Traeger (Platz) oder -1 */
    int side;                    /* W890: Seite, der der Container gehoert (0/1) */
    bot_vec3 home;               /* W890: Heimatlage (Wertung/Zeitablauf setzt ihn hierhin) */
    int stock;                   /* W890: Bestand der Container-Seite (sinkt bei jeder gegnerischen Wertung), < 0 = unbekannt */
    int n_zone; bot_vec3 zone[BOT_CTC_ZONES]; /* W890: Wertungsorte fuer den Gegner dieses Containers (Basen mit Besitzer = Gegenseite) */
} bot_container;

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
    BOT_WD_AREA = 1u << 8, BOT_WD_GRAVITY = 1u << 9, BOT_WD_ENERGY = 1u << 10, BOT_WD_TRAJ = 1u << 11,
    BOT_WD_AIMMIN = 1u << 12, BOT_WD_VAIM = 1u << 13 /* W730 */, BOT_WD_GUIDE = 1u << 14 /* W733 */,
    BOT_WD_MELEE_LEN = 1u << 15 /* W805 */
};
enum { /* bot_vt_data.valid (Zusatzfelder) */
    BOT_VD_ACCEL = 1u << 0, BOT_VD_ARM = 1u << 1, BOT_VD_CLIMB = 1u << 2, BOT_VD_FORD = 1u << 3,
    BOT_VD_DODGE = 1u << 4, BOT_VD_GEN = 1u << 5, BOT_VD_ALLOWED = 1u << 6, BOT_VD_ROLE = 1u << 7,
    BOT_VD_RADIUS = 1u << 8, BOT_VD_HALFW = 1u << 9 /* W698 */, BOT_VD_LOCKR = 1u << 10 /* W717 */, BOT_VD_GEO = 1u << 11 /* W719 */,
    BOT_VD_FIXED = 1u << 12 /* W803 */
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
    double aim_min;              /* W730: Steilfeuer - kleinste Entfernung der Auto-Elevation des Spiels (Waffe+0x20, FUN_000CCB30: naeher zielt das
                                  * Spiel auf diese Entfernung), mit BOT_WD_AIMMIN */
    double v_aim;                /* W730: Geschwindigkeit, mit der das Spiel die Elevation loest (FUN_000CF220: Raketen Waffe+0x08 x 0,8 x v), mit BOT_WD_VAIM */
    /* W733 (mit BOT_WD_GUIDE): Lenkung und Zuender aus dem Waffensatz */
    int guide;                   /* Lenkklasse Waffe+0x3D (FUN_000CBAA0: 1/2/3/5 Wenderate und Suchkegel, 0 = keine Lenkung) */
    int fuse;                    /* Zuender Waffe+0x4C (FUN_000D3C50, Tabelle 0x277FAC: 4 Aufschlag mit Flaeche, 7 Luftzerleger) */
    double burst_r;              /* Waffe+0x18: bei Zuender 4/7 Wirkradius waagrecht um den Sprengpunkt (FUN_000CF8F0, VT darunter) */
    double v_max_f, accel_f;     /* Raketen: Hoechstfaktor der Geschwindigkeit (Waffe+0x08) und Faktor je Tick bis dahin (Waffe+0x0C) */
    /* W800 (mit BOT_WD_GUIDE): Flaechenwirkung */
    int dmg_min;                 /* Waffe+0x36: Schaden fuer jeden VT im Wirkradius ausser dem direkt getroffenen (FUN_000D52A0; 0 = voller Schaden) */
    double fan_deg;              /* Waffe+0x3E: Faecher je Projektil (Grad, (i - (n-1)/2) x fan_deg, FUN_000CCFB0), Mehrfachraketen 2 */
    /* W805 (mit BOT_WD_MELEE_LEN): Nahkampf-Trefferpruefung des Spiels (Zuender 5, FUN_000D61F0) - 3 x 3 Strahlen vom Waffen- bzw. Rumpfknoten nach vorn,
     * Laenge melee_len (Waffe+0x18, bei den Rumpf-Nahkampfwaffen doppelt), seitlich 0 / +-3 m */
    double melee_len;            /* Strahllaenge (m) */
    int melee_body;              /* 1 = Strahlen vom Rumpfknoten (Rumpf muss zum Ziel zeigen), 0 = vom Waffenknoten (Arm) */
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
    /* W803 Ausruestungsregel des Spiels, mit BOT_VD_FIXED: feste Waffe je Slot (Index in bot_map.weapon, BOT_NONE = frei; Slot-Sperre +
     * Werks-Ausruestung) und in freien Slots waehlbare Waffen (Auswahlliste ohne Filter des Spiels; Bit i = bot_map.weapon[i]) */
    uint16_t fixed[BOT_WSLOTS];
    uint64_t pick;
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
    /* W730: 1 = das Spiel richtet das Rohr selbst aus (LoC FUN_000B8B00/FUN_0008E2B0/FUN_000CCB30): Zielpunkt mit Lock = Zielknoten, ohne Lock
     * Augenknoten + Fadenkreuz-Strahl x Reichweite der Waffe; die Elevation loest das Spiel ballistisch auf diesen Punkt (Flugbahntyp 0/4 hoher
     * Ast, nur zwischen aim_min und r_max, sonst feste Entfernung). Steilfeuer trifft damit nur unter Lock, freies Direktfeuer stellt den
     * Strahl so, dass die Bahn zum Zielpunkt durch das Ziel geht (bot_aim_ray_pitch). 0 = Rohr folgt dem Arm (Ersatzwelt ohne Spielmodell). */
    int aim_rmax;
    /* W732 Hochschalten in den 5. Gang ab g5_up x v_max (Anteil), zurueck in den 4. unter g5_down x v_max. Gangprobe W732 (LoC, Tempo ueber
     * 4 Ticks): der 5. Gang zog ab 0,45 x v_max in jedem Fall (z. B. VT 18 19,8 -> 53,6 m/s in 6 s), bei <= 0,32 kroch oder verzoegerte er
     * (VT 23, VT 5); aus dem Stand kriecht er (W662 S22: ~9 m/s) */
    double g5_up, g5_down;
    /* W734 Schaltfolge nach Tempo: aus niedrigem Tempo zieht ein hoher Gang kaum (Anfahrprobe W734, LoC: 5. Gang aus dem Stand 0 m in 20 s,
     * 4. Gang VT 5 6-11 m/s ueber 20 s, 2. Gang 12-13 m/s nach 6 s; Fahrspur TA2: 4. Gang Vollgas 30 s bei ~11 m/s). 1 = hoch in Gang g+1 ab
     * stage_up x Spitze(g) (Spitze = gear_speed x v_max; in den 5. ab g5_up x v_max) bzw. wenn Gang g ausgefahren ist (Tempo steigt in 1,5 s
     * nicht mehr), zurueck unter stage_down x Spitze(g-1); ein Hochschalten, nach dem das Tempo faellt, wird zurueckgenommen und in diesem Leben
     * erst 2 m/s schneller wiederholt. 0 = Gang nach Fahrwunsch (W662/W732, Ersatzwelt ohne Gangwirkung). */
    int gear_stage;
    double stage_up, stage_down;
#define BOT_PARK_WAIT_MAX 200 /* W734: Ausparken - Wartebudget je Gedraenge (Ticks) */
#define BOT_LOC_G5_UP 0.48   /* W732: LoC-Werte (loc_bot.c, Selbsttest S57) */
#define BOT_LOC_G5_DOWN 0.40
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
    int aim_flat;                /* W730: das Spiel loest die Elevation flach-ballistisch auf seinen Zielpunkt (Flugbahntyp 1/2/3/9/13, FUN_000CCB30) */
    double v_aim;                /* W730: Geschwindigkeit dieser Loesung (Raketen hoeher als v_proj), sonst v_proj */
    /* W733: Lenkmodell des Spiels (FUN_000CBAA0), nur mit BOT_WD_GUIDE - sonst 0 (alte Regeln) */
    double turn_yaw, turn_pitch; /* Wenderate je Tick (rad), voll nach dem Anlauf */
    double seeker_cone;          /* Suchkegel (Gier, rad): liegt das Ziel ausserhalb, verliert die Rakete es */
    double v_max_f, accel_f;     /* Geschwindigkeit je Tick = v_proj x BOT_TICK_S x min(v_max_f, accel_f^n) */
    int airburst;                /* Luftzerleger (Zuender 7): zerlegt sich unter Lock <= burst_r/2 waagrecht vom Ziel, erst nach aim_min Flugweg */
    /* W800: Flaechenwirkung des Spiels (FUN_000CF8F0/FUN_000D52A0), nur mit Spielmodell und Zuender 4/7 - sonst 0 (alte Annahme area_radius) */
    double burst_r;              /* Wirkradius waagrecht um den Sprengpunkt (Waffe+0x18): jeder Gegner-VT darunter nimmt area_share x Schaden */
    double area_reach;           /* waagrechte Ablage Ziel - Bahn, bis zu der das Ziel in der Flaeche liegt: Zuender 4 burst_r (Sprengung ueber dem
                                  * Zielpunkt), Zuender 7 burst_r / 2 (Zerlegung unter Lock erst so nah am Ziel) */
    double area_share;           /* Schaden in der Flaeche / voller Schaden (Waffe+0x36 / +0x24; 1 wenn +0x36 = 0) */
    double fan;                  /* Faecher je Projektil (rad, Waffe+0x3E), 0 = keiner */
    int n_proj;                  /* Projektile je Schuss (Faecher) */
    /* W805 Nahkampf (nur melee): Strahllaenge der Trefferpruefung (m) und Bezug (1 Rumpf, 0 Arm), LOC_BOT_AI §36 */
    double melee_len;
    int melee_body;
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
    double evade_view;           /* W735: Wahrnehmungskegel beim Ausweichen (Halbwinkel rad um die Arm-Gier): ein Geschoss loest Ausweichen nur aus, wenn
                                  * es oder sein Schuetze darin liegt, das Spiel warnt (BOT_F_EVWARN) oder Treffer den Bot aufmerksam gemacht haben
                                  * (aware_*); >= BOT_PI = rundum. Nutzer 8.12.: Godlike rundum, Ass ~200 Grad, Veteran 180 Grad, Rekrut 90 Grad (ganzer Winkel) */
    int aware_hits;              /* W735: so viele Treffer (LP-Verlust) in Folge (Abstand <= BOT_AWARE_TICKS) machen aufmerksam: danach gilt die Wahrnehmung
                                  * BOT_AWARE_TICKS lang rundum (Beschuss von hinten ohne Warnung) */
    double aware_delay_s;        /* W735: Verzoegerung vom ausloesenden Treffer bis zur Aufmerksamkeit (s) */
    double chaff_reaction_s;     /* W738: Chaff - Reaktion ab der Wahrnehmung einer Lenkwaffe auf mich (s, gestreut wie die Reaktion); Fenster ueber evade_timing */
    double chaff_prob;           /* W738: Chaff - Wahrscheinlichkeit des Wurfs je wahrgenommener Lenkwaffe auf mich (unabhaengig vom Seitenschritt) */
    double w_sit;                /* W804: Lagebewusstsein 0..1 (bot_threat.c, LOC_BOT_AI §35): Bedrohungsbild nur aus Wahrgenommenem, Zielwahl nach Wert
                                  * (Exponent auf den Wert-Faktor), Rueckzug nach Kampfbilanz statt fester LP-Schwelle, Rueckzugsweg aus der Sicht der
                                  * Gegner; 0 = alte Zielwahl/Rueckzug (Rekrut: naechstes Ziel, Rueckzug nie) */
    double w_hold;               /* W809: Stellungstreue 0..1 (BOT_F_POSKEEP, LOC_BOT_AI §40): das bisherige Stellungsziel bleibt Kandidat, ein anderer
                                  * gewinnt erst mit BOT_HOLD_MARGIN x w_hold Vorsprung (Wechselschwelle); 0 = Wahl je Takt wie bisher */
    double w_range;              /* W810: Kampfentfernung nach Waffe 0..1 (bot_range.c, LOC_BOT_AI §41): Wunschentfernung aus dem Austausch eigene gegen
                                  * wahrgenommene Gegnerwaffe als Band der Stellungswahl, Lenkwaffen gegen einen Gegner mit beobachtetem Chaff realistisch
                                  * (Anteil w_range); 0 = wie vorher */
    double w_wsel;               /* W815: Waffenwahl nach gemessener Trefferchance je Entfernung 0..1 (bot_wsel.c, LOC_BOT_AI §43): Anteil der Messtabelle an
                                  * der Trefferchance der Waffenwahl, Lenkwaffen gegen wahrgenommenen Chaff, Feuer ohne Chance halten; 0 = wie vorher */
    double w_escort;            /* W918 Block 3: Conquest-Begleiter schirmt den Einnehmer ab 0..1 (bot_cq.c bot_cq_plan): ist der verbuendete Einnehmer noch
                                  * unterwegs (ausserhalb Radius + 150 m) und ein bekannter Gegner hoechstens BOT_ESC_SCREEN_R x w_escort m von ihm weg, faehrt der
                                  * Begleiter auf einen Punkt BOT_ESC_SCREEN_D m vor dem Einnehmer Richtung dieses Gegners (zwischen beide) statt zur Basis;
                                  * 0 = wie vorher (Begleiter faehrt in den Radius der Zielbasis); Standard Veteran 0,5, Ass/Godlike 1 (LOC_BOT_AI §52.7) */
    double w_armface;            /* W918 Block 7: Rumpf zum Ziel im Kontakt 0..1 (bot_tactic.c arm_face): liegt das sichtbare Ziel in Reichweite einer bereiten
                                  * Direktwaffe von der Fahrtrichtung aus ausserhalb des Armbereichs (arm_range - BOT_ARMFACE_MARGIN), lenkt der Bot den Kurs
                                  * hoechstens BOT_ARMFACE_MAX x w_armface rad zum Ziel hin ab, damit der Rumpf das Ziel im Schwenkbereich des Arms haelt;
                                  * 0 = wie vorher (Rumpf folgt dem Weg, ohne Lock fast kein Feuer - W921 §53.1) */
    /* W938: verworfene W918-Felder w_strafe/w_lowret/w_escfight (Block 1), w_strafe_cov (Block 2), w_strafe_base (Block 2-4), w_esc_eng/w_esc_near/
     * w_path_thr (Block 6) und w_af_notake (Block 8) entfernt (LOC_BOT_AI §52.3, §52.6, §52.8, §52.11-§52.13, §54) */
} bot_profile;
#define BOT_ESC_SCREEN_R 700.0  /* W918 Block 3: Gegner so nah am Einnehmer (m, x w_escort) loest die Abschirmung aus */
#define BOT_ESC_SCREEN_D 120.0  /* W918 Block 3: Abschirmpunkt so weit vor dem Einnehmer Richtung Gegner (m, hoechstens halber Abstand) */
#define BOT_ARMFACE_MAX 0.9     /* W918 Block 7: groesste Kursablenkung zum Ziel (rad, x w_armface) */
#define BOT_ARMFACE_MARGIN 0.15 /* W918 Block 7: Rand zum Armbereich (rad) */
#define BOT_F_ALL 0xFFFFFFFFu
#define BOT_F_LOCKFIRE (1u << 0) /* W663: Lock-Kandidat nutzen, Direktfeuer nur mit Lock (wenn vm.lock_fire) */
#define BOT_F_AIMGATE (1u << 1)  /* W663: freies Feuer nur, wenn der Arm tatsaechlich auf dem Haltepunkt steht */
#define BOT_F_AIMLOOP (1u << 2)  /* W663: Zielregelkreis; W699: Hebel-Vorsteuerung ueber das Armgesetz (arm_track) */
#define BOT_F_FSS (1u << 5)      /* W685: FSS nutzen (Vorhalt des Spiels unter Lock) - Rekrut nicht */
#define BOT_F_CONVOY (1u << 4)   /* W663: Kolonne - Verbuendeten in der eigenen Fahrspur folgen bzw. Vorfahrt nach Lage (statt Warten nach Platz) */
#define BOT_F_HUMANDODGE (1u << 6) /* W690: Seitenschritt auch nach Treffern ohne erkannte Bedrohung (menschliche Gewohnheit; nur Referenz) */
#define BOT_F_LEADFREE (1u << 3) /* W663: gegen querfahrende Ziele (Vorhalt > 4 m) frei mit eigenem Vorhalt statt Lock (Lock zielt ohne Vorhalt) */
#define BOT_F_CTC (1u << 20)     /* W890 (#264): Capture the Container mit Rollen (bot_ctc.c) - Labor-A/B schaltet es fuer eine Seite ab (alte Regel W691) */
#define BOT_F_CQ (1u << 31)     /* W893 BOT-CQ-BASES: Conquest mit Rollen um die Basen (bot_cq.c) - Labor-A/B schaltet es fuer eine Seite ab (Stand W891) */
#define BOT_F_GRAB (1u << 30)   /* W890 BOT-CTC-GRAB: Holer greift den Container mit dem Manipulator (bot_manip.c) - Labor-A/B und Gegenprobe S78F */
#define BOT_F_ACETAC (1u << 7)   /* W699: Ass-Taktikbausteine von Gefechtsmodell 2 (Lagebild, Buendeln, Schwaechen voll, Weben, Rumpf) */
#define BOT_F_TEAM (1u << 8)     /* W691: Teamtaktik aus dem gemeinsamen Lagebild (bot_team.c; Labor-A/B schaltet sie fuer eine Seite ab) */
/* W723 Stellungsguete (wirken nur mit Profil w_pos > 0; Labor-A/B je Baustein) */
#define BOT_F_POSLOS (1u << 9)   /* W723: Stellungswahl allein am Ziel - weitere Gegner zaehlen nur, wenn sie die Stellung sehen */
#define BOT_F_FLANKWV (1u << 10) /* W723: Gefechtsbewegung flacher zum Ziel und zur Flanke (Kreisen) */
#define BOT_F_FOCUS (1u << 11)   /* W723: Fokusziel des Teams staerker halten (x w_pos; Zielwahl nach Gefahr/Schwaeche: W685/W690/W691) */
#define BOT_F_RETREAT (1u << 12) /* W723: Rueckzug bei Ueberzahl/Munition, Deckung auch vor den uebrigen Gegnern */
#define BOT_F_PATHCUT (1u << 13) /* W732: Grobweg auf der Anfahrt schneiden (gerade Linie frei und nicht teurer) - Rekrut nicht (Stufenmerkmal) */
#define BOT_F_MARCHARC (1u << 28) /* W814: Bogen auf der Anfahrt - auf freier Strecke mit Tempo um die Kurve statt fuer den vollen Hebel zu bremsen (bot_arc_look, LOC_BOT_AI §45) */
#define BOT_F_GEARPULL (1u << 27) /* W814: Zugpruefung auf der Anfahrt - ein hochgeschalteter Gang, der nicht zieht, wird zurueckgenommen (bot_pilot.c, LOC_BOT_AI §45) */
#define BOT_F_REVSTAND (1u << 19) /* W806: rueckwaerts zum nahen Stellungsziel (W719) auch, wenn der Kurs eine Wende im Stand verlangt - dort griff W719 nie */
#define BOT_F_SLOPE (1u << 16)   /* W801 (#237): Direktfeuer erst, wenn das Rohr des Spiels auf dem Ziel-Nick steht und die Muendung das Ziel sieht (Rekrut
                                  * doppelte Toleranz, Muendung gelegentlich ungeprueft) */
#define BOT_F_AREA (1u << 15)    /* W800: Flaechenwirkung (Wirkradius aus dem Waffensatz) in Trefferchance, Waffen- und Zielwahl - dosiert nach Stufe (bot_area_use) */
#define BOT_F_RANGE (1u << 26)  /* W810: Kampfentfernung nach Waffe (Profil w_range, bot_range.c) - Labor-A/B schaltet sie fuer eine Seite ab */
#define BOT_F_SIT (1u << 17)     /* W804: Lagebewusstsein (Profil w_sit: Bedrohungsbild, Zielwahl nach Wert, Rueckzug nach Lage) - Labor-A/B schaltet es fuer eine Seite ab */
#define BOT_F_WSEL (1u << 29)   /* W815: Waffenwahl nach gemessener Trefferchance (Profil w_wsel, bot_wsel.c) - Labor-A/B schaltet sie fuer eine Seite ab */
#define BOT_F_MELEE (1u << 18)   /* W805: Nahkampfmodell (bot_melee.c, LOC_BOT_AI §36) - Anfahrt, Schlag, Abbruch, Abstand zu Nahkaempfern; je Stufe dosiert
                                  * (bot_melee_use); Labor-A/B schaltet es fuer eine Seite ab */
#define BOT_F_FLANKBIND (1u << 21) /* W807: Flanke nur gegen ein gebundenes Ziel - ohne Partner am Ziel (Team-Lagebild) zaehlt der Totwinkel weniger, gegen
                                  * ein Ziel, das auf mich zielt, kaum (x w_pos; LOC_BOT_AI §38) */
#define BOT_F_LOS2 (1u << 22)   /* W807: Stellung bricht die Sichtlinie zu weiteren Bedrohern - Anteil ihres Feuers auf mir aus dem Bedrohungsbild (W804), verdeckt
                                  * x (1 - 0,9 w_pos); allein am Ziel, Veteran grob (x w_pos), Ass/Godlike mit Lagebild */
#define BOT_F_POSKEEP (1u << 23) /* W809 (vorher W807 B3): Stellung halten - die bisherige Stellung (relativ zum Ziel) bleibt Kandidat, auf dem Weg dorthin
                                  * gewinnt ein anderer erst mit Vorsprung BOT_HOLD_MARGIN x w_hold (Profil w_hold, bot_position.c bot_pos_keep_*) */
#define BOT_F_POSHYST (1u << 25) /* W809: Hysterese der Umschalter Anfahrt/Abfangen in der Stellungswahl (BOT_HOLD_HYST x w_hold, bot_pos_hyst) */
#define BOT_HOLD_MARGIN 0.15    /* W809: Wechselschwelle bei w_hold 1 - Anteil am groesseren Betrag (bisherige Stellung / bester Rasterpunkt) */
#define BOT_HOLD_R 60.0         /* W809: angekommen (Gefechtsbewegung um das Stellungsziel) bzw. Wechsel > so viel m */
#define BOT_HOLD_T 300          /* W809: hoechstens so viele Ticks (10 s) gilt die Wechselschwelle auf dem Weg zu einer Stellung */
#define BOT_HOLD_HYST 0.12      /* W809: Hysterese der Umschalter Abfangen/Anfahrt bei w_hold 1 - Austritt bei (1 - 0,12) x Eintrittsschwelle */
#define BOT_F_POSGRID (1u << 24) /* W807: Stellungsraster an meiner Peilung vom Ziel statt an seiner Rumpfgier - dreht das Ziel, bleiben die Kandidaten stehen (x w_pos: an/aus) */
#define BOT_F_EVWARN (1u << 14)  /* W735: Warnton des Spiels (Geschoss unter Lock auf mich, Lenkrakete <= 1000 m) gilt beim Ausweichen als Wahrnehmung - Rekrut nicht (reagiert nicht auf den Ton) */
#define BOT_AWARE_TICKS 200        /* W735: Treffer-Aufmerksamkeit haelt 10 s (rundum); Treffer mit hoechstens diesem Abstand zaehlen in Folge */
#define BOT_AWARE_MIN_HP 1.0       /* W735: LP-Verlust je Tick ab dem ein Treffer zaehlt */

/* W690: BOT_PROFILE_REF = menschenaehnlicher Referenz-Gegner (nur Labor/DIAG, nicht in der Lobby): faehrt wie ein geuebter Spieler -
 * immer Lock und FSS, schiesst grosszuegig, weicht Raketen mit menschlicher Reaktion aus und tritt nach Treffern zur Seite, Gang 5,
 * volles Gefechtsmodell ohne die Ass-Merkmale. Massstab fuer "Ass schlaegt gute Menschen" (LOC_BOT_AI §13). */
/* W691: BOT_PROFILE_GODLIKE = 4. Stufe (Lobby/Launcher/Bot-Liste): Reflexe am Spiellimit (framegenau), knappe Teil-Seitenschritte nur gegen
 * echte Treffer, volle Team- und Ass-Taktik. Fair wie alle Stufen: nur Beobachtbares (Team-Sicht), keine verborgenen Infos.
 * Die Referenz (nur Labor) liegt dahinter. */
enum { BOT_PROFILE_RECRUIT = 0, BOT_PROFILE_VETERAN = 1, BOT_PROFILE_ACE = 2, BOT_PROFILE_GODLIKE = 3, BOT_PROFILE_REF = 4,
       BOT_PROFILE_LOBBY_N = 4, BOT_PROFILE_COUNT = 5 };
const bot_profile *bot_profile_builtin(int level);

/* W738 Staerkeregler (Kampagne: Staerke je Gefecht fuer ~50 % Siegchance, KONZEPT_KAMPAGNE §2.1; LOC_BOT_AI §30): eine Ganzzahl
 * 0..BOT_POWER_MAX, die Stufen liegen genau auf den Vielfachen von BOT_POWER_STEP (Rekrut 0, Veteran 100, Ass 200, Godlike 300).
 * Dort gibt bot_profile_power byte-gleich das eingebaute Profil; dazwischen je Zahlenfeld linear zwischen den beiden Nachbarstufen
 * (monoton je Intervall), Stufenmerkmale (hoechster Gang, Gefechtsmodell, Verhaltensbits) wechseln fest ab der Intervallmitte
 * (BOT_POWER_STEP / 2). Reine Ganzzahl-Eingabe und feste Rechenregel: gleich auf allen Clients; uebertragen wird die Zahl ueber die
 * Bot-Liste des Hosts (SBBT v3, loc_botroster.h). Die Referenz (Profil 4, nur Labor) liegt nicht auf der Skala. */
#define BOT_POWER_STEP 100
#define BOT_POWER_MAX (BOT_POWER_STEP * BOT_PROFILE_GODLIKE)
/* Profil fuer Staerke power (ausserhalb 0..BOT_POWER_MAX: geklemmt). Rueckgabe 0 = ok, -1 = out fehlt. */
int bot_profile_power(int power, bot_profile *out);
static inline int bot_power_of_level(int level) { return level * BOT_POWER_STEP; }
/* W738 Feldtabelle des Reglers (auch Labor-A/B "Feld aus einer anderen Stufe", Selbsttest S64): Name, Art, Lage im Profil */
enum { BOT_PF_DOUBLE = 0, BOT_PF_INT = 1, BOT_PF_FEAT = 2 };
typedef struct bot_profile_field {
    const char *name;
    int kind;     /* BOT_PF_*: DOUBLE linear, INT/FEAT Stufenmerkmal (Schwelle) */
    int offset;   /* offsetof(bot_profile, ...) */
} bot_profile_field;
int bot_profile_fields(const bot_profile_field **out); /* Anzahl der Felder */
/* Feld i (Tabelle) von src nach dst kopieren (Labor-A/B); 0 = ok */
int bot_profile_copy_field(bot_profile *dst, const bot_profile *src, int i);

/* ------------------------------------------------------------------ Zustand je Bot (Block ohne Zeiger) */
/* W732 Marsch-Kennzahl: Grund fuer einen Gang unter dem 5. (vorwaerts) bzw. fuer gedrosseltes Tempo aus der Navigation */
enum { BOT_GW_PROFILE, BOT_GW_FINE, BOT_GW_BUILD, BOT_GW_WANT, BOT_GW_TARGET, BOT_GW_ALLY, BOT_GW_TURN, BOT_GW_ACCEL, BOT_GW_TERRAIN,
       BOT_GW_BAL, BOT_GW_OTHER, BOT_GW_N };
enum { BOT_NW_FREE, BOT_NW_UNSTUCK, BOT_NW_ARRIVED, BOT_NW_PARK, BOT_NW_STAGGER, BOT_NW_PART, BOT_NW_CONVOY, BOT_NW_AVOID,
       BOT_NW_FINE, BOT_NW_CORNER, BOT_NW_ARRIVE, BOT_NW_TACTIC, BOT_NW_N };
/* W806 Kennzahl: Bewegungsart im Gefecht (Fahrer-Ergebnis je Tick; Ausweichen/Halten aus dem Fahrbefehl, der Rest aus der Taktik) */
enum { BOT_MV_MOVE, BOT_MV_HOLD, BOT_MV_WEAVE, BOT_MV_ORBIT, BOT_MV_EVADE, BOT_MV_REV, BOT_MV_N };
enum { BOT_INT_IDLE, BOT_INT_ATTACK, BOT_INT_FLANK, BOT_INT_COVER, BOT_INT_RETREAT, BOT_INT_ESCORT, BOT_INT_BASE,
       BOT_INT_CONTAINER, BOT_INT_ARTY, BOT_INT_SNIPE, BOT_INT_SEARCH,
       BOT_INT_FOLLOW, /* W731: Befehl eines Fuehrers (COMM) - Formation, Auffaechern, Rueckweg zur Basis (bot_comm.c) */
       BOT_INT_COUNT };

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
    /* W805 Nahkampf (bot_melee.c, LOC_BOT_AI §36): Anfahrten (Beginn) / Schlaege (Abzug) / davon aus der Anfahrt / Abbrueche je Grund (BOT_MEL_AB_*: gedreht, Sicht, Zielwechsel, Zeit, Absicht, Abstand, ungedeckt) /
     * Ticks in der Anfahrt / Ticks Abstand halten vor einem Nahkaempfer / Ticks Nahkampfwaffe gewaehlt */
    uint32_t mel_go, mel_strike, mel_strike_go, mel_abort[7], mel_ticks, mel_away, mel_sel;
    uint32_t mel_win[3];         /* W805: Ticks ohne Anfahrt mit Ziel sichtbar in Anfahrtsweite / davon Ziel zu mir gedreht / davon weiterer Gegner zielt auf mich */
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
    uint32_t gm_chaff, gm_track, gm_los; /* W733: Ticks Lenkwaffe zurueckgehalten: Chaff-Wolke des Ziels / Lenkung haelt das Ziel nicht / Kuppe vor der Muendung */
    uint32_t ar_pick;            /* W800: Zielwechsel, die der Flaechenbonus entschied (weitere wahrgenommene Gegner in der Flaeche um das Ziel) */
    uint32_t sl_brl, sl_los, sl_rk; /* W801 (#237): Ticks Direktfeuer zurueckgehalten: Rohr noch nicht auf dem Ziel-Nick / Gelaende vor der Muendung;
                                  * Ticks, in denen der Rekrut trotz Gelaende vor der Muendung schoss (Stufenmerkmal) */
    uint32_t rsp_lives, rsp_early, rsp_avoid, rsp_team, rsp_hold, rsp_hold_ticks; /* W727 (#223): Leben / frueher Tod an der Ausrueck-Basis
                                  * (<= BOT_RSP_EARLY_S, <= BOT_RSP_EARLY_M) / Wahl wich einer gemiedenen Basis aus / Wahl wich wegen Team-Sicht aus /
                                  * STANDBY-Phasen mit Warten (keine Alternative) / Ticks gewartet */
    uint32_t rsp_start_sum, rsp_start_n, rsp_d40_sum, rsp_d40_n; /* W727: Ticks Ausruecken -> Cockpit laeuft (Startsequenz, stehend) / Leben;
                                  * Abstand (m) zum Ausrueckpunkt BOT_RSP_EARLY_S nach dem Ausruecken / Leben, die so lange dauerten */
    uint32_t ord_n[5];           /* W731: angenommene Befehle je BOT_ORD_* (Index 0 = Zuordnungen beendet) */
    uint32_t ord_ticks[5];       /* W731: Lebens-Ticks je BOT_ORD_* (Index 0 = ohne Fuehrer) */
    uint32_t ord_fol_n, ord_fol_sum; /* W731: Ticks BACKUP nach dem Aufschliessen (Wirkung erreicht) / Summe Abstand zum Sollpunkt (m) */
    uint32_t ord_lead_n, ord_lead_sum; /* W731: Ticks unter Befehl / Summe Abstand zum Fuehrer (m) */
    uint32_t ord_eff_n[5], ord_eff_sum[5]; /* W731: je BOT_ORD_* Befehle mit Wirkung / Summe Ticks Befehl -> Wirkung (BACKUP: <= 40 m am
                                  * Sollpunkt, ATTACK: erster Abzug auf das Befehlsziel, DISPERSE: 100..300 m vom Fuehrer, DISENGAGE: an der Basis) */
    uint32_t ord_tgt_fire;       /* W731: Abzug-Ticks auf das ATTACK-Ziel */
    uint32_t ord_jam;            /* W737: Ticks BOT_INT_FOLLOW weit vom Sollpunkt (> Ankunft + 13 m) mit < 1,5 m/s (Stau/Feststecken) */
    uint32_t ord_close;          /* W737: Ticks unter Befehl mit einem verbuendeten VT naeher als 2 Rumpfradien + 6 m (Gedraenge) */
    uint32_t ord_pt_n[4];        /* W737: Ticks BOT_INT_FOLLOW je Sollpunkt-Kandidat (0 Formation, 1/2 naeher, 3 Abstand halten) */
    /* W732 Ausruecken/Marsch (nur Zaehler): Marsch = Cockpit laeuft, noch kein Kontakt in diesem Leben */
    uint32_t mar_dead_sum, mar_dead_n; /* Ticks ohne KI zwischen zwei Leben (Wrack, STANDBY, Basiswahl) / Luecken */
    uint32_t mar_ticks;          /* Marsch-Ticks (alle Leben) */
    uint32_t mar_gear[7];        /* Marsch-Ticks je gesetztem Gang (0 = R, 1..5; 6 = Stand/kein Gas) */
    uint32_t mar_gwhy[BOT_GW_N]; /* Marsch-Ticks vorwaerts unter dem 5. Gang je Grund (BOT_GW_*) */
    uint32_t mar_nwhy[BOT_NW_N]; /* Marsch-Ticks mit Fahrwunsch unter 0,9 x Hoechsttempo je Grund der Navigation (BOT_NW_*) */
    uint32_t mar_slow;           /* Marsch-Ticks mit weniger als 3 m/s */
    uint32_t mar_unstuck;        /* Marsch-Ticks in einer Befreiungsphase */
    uint32_t mar_int[BOT_INT_COUNT]; /* Marsch-Ticks je Absicht */
    uint32_t mar_v10;            /* Summe Tempo x 10 (m/s) ueber die Marsch-Ticks */
    uint32_t mar_cpath, mar_cline, mar_cn; /* Leben mit Kontakt: Fahrweg (m) / Luftlinie Loslaufen -> Kontaktpunkt (m) / Anzahl */
    uint32_t mar_lowg;           /* Marsch-Ticks mit Gang 4 bei mindestens 0,9 x Hoechsttempo gewuenscht und offener Strecke (Kandidat 5. Gang) */
    uint32_t path_cut;           /* W732: Grob-Wegpunkte uebersprungen (gerade Linie frei und nicht teurer) */
    uint32_t mar_xticks, mar_xstand, mar_xnw[BOT_NW_N]; /* W732: Ausruecken (Marsch bis 200 m vom Startpunkt): Ticks / unter 1 m/s / je Navigationsgrund */
    /* W814 Anfahrt (nur Zaehler, LOC_BOT_AI §45): Marsch bis zum ersten Kontakt geteilt in Phase U (noch kein Ziel) und K (Ziel bekannt, noch kein
     * Kontakt) - je Phase Ticks / Gang (0 = R, 1..5, 6 = Stand) / Tempo-Summe x 10 / Grund unter dem 5. Gang (BOT_GW_*) / Fahrwunsch < 0,9 v_max je
     * Grund der Navigation (BOT_NW_*); Phase U: Ticks mit Zusammenhalt (leash < 1), Ticks je Absicht; Phase K: Leben / Summe Zielabstand beim ersten
     * Ziel (m) / Summe Ticks Loslaufen -> erstes Ziel; beim ersten Kontakt: Verbuendete in 400 m (Summe) / Kontakte ohne Verbuendeten in 400 m */
    uint32_t ap_u_ticks, ap_u_gear[7], ap_u_v10, ap_u_gw[BOT_GW_N], ap_u_nw[BOT_NW_N], ap_u_leash, ap_u_int[BOT_INT_COUNT];
    uint32_t ap_k_ticks, ap_k_gear[7], ap_k_v10, ap_k_gw[BOT_GW_N], ap_k_nw[BOT_NW_N];
    uint32_t ap_k_n, ap_k_dsum, ap_k_tsum;
    uint32_t ap_c_ally, ap_c_alone;
    uint32_t ap_c0_sum, ap_c0_n; /* W814: erstes Leben (Missionsstart): Summe Ticks Loslaufen -> Erstkontakt / Anzahl (Neustarts beginnen an vorderen Basen) */
    uint32_t ap_pull_n, ap_pull_back; /* W814 Zugpruefung (BOT_F_GEARPULL): gepruefte Hochschaltungen / davon zurueckgenommen (Gang zog nicht) */
    uint32_t ap_arc_n, ap_arc_keep; /* W814 Bogen auf der Anfahrt (BOT_F_MARCHARC): Ticks mit Kursfehler 0,3-0,6 rad, in denen der Fahrer sonst fuer den vollen
                                  * Hebel bremst / davon Bogen mit Tempo (passt vor die naechste Wand und erreicht den Lenkpunkt) */
    /* W806 Tempo im Gefecht (Ziel sichtbar in Reichweite einer Direktwaffe): Ticks / je gesetztem Gang (0 = R, 1..5, 6 = Stand) / Summe Tempo x 10 /
     * unter 3 m/s; je Bewegungsart BOT_MV_*: Ticks / Summe Tempo x 10 / Stand oder 1.-2. Gang */
    uint32_t cb_ticks, cb_gear[7], cb_v10, cb_slow;
    uint32_t cb_mv[BOT_MV_N], cb_mv_v10[BOT_MV_N], cb_mv_low[BOT_MV_N];
    uint32_t cb_mo, cb_nw[BOT_NW_N], cb_gw[BOT_GW_N], cb_turn; /* W806: davon Stellungswechsel/Kreisen: Ticks / Fahrwunsch < 0,9 v_max je Grund der Navigation /
                                  * Gang unter dem 5. je Grund (BOT_GW_*) / Kursfehler > 0,6 rad (Fahrer nimmt Tempo zurueck) */
    /* W806 Wende nach dem Loslaufen (Index 0 = erstes Leben/Missionsstart, 1 = Neustart): Leben / Summe Kursfehler beim ersten Fahrbefehl (Fahrt oder Ausrichten, rad x 100) /
     * Summe Ticks erster Fahrbefehl -> Kursfehler erstmals unter 0,6 rad / Ticks Drehen im Stand (< 1 m/s, Kursfehler > 0,6 rad) vor 200 m /
     * Summe Ticks Loslaufen -> 200 m / Leben mit 200 m */
    uint32_t rs_n[2], rs_e100[2], rs_turn[2], rs_spin[2], rs_x[2], rs_xn[2];
    /* W735 Wahrnehmung beim Ausweichen, je anfliegendem Geschoss (Bahn bis 4 s, Kandidat von proj_threat) einmal nach dem Vorbeiflug gezaehlt, je
     * Klasse BOT_PV_SEEN (Geschoss oder Schuetze im Hauptmonitor), BOT_PV_WARN (nur Warnung des Spiels: Geschoss unter Lock auf mich bzw. Lenkrakete
     * <= 1000 m), BOT_PV_BLIND (nichts davon - ein Mensch sieht es nicht kommen): Geschosse / davon ausgewichen (Schritt, Lenken, Tempo) / davon
     * getroffen (LP-Verlust >= halber Geschoss-Schaden) / getroffen trotz Ausweichen */
    uint32_t pv_thr[3], pv_dodge[3], pv_hit[3], pv_hitd[3];
    uint32_t pv_skip, pv_skiphit; /* W735: ohne Ausweichen als "geht vorbei" eingestuft (dodge_margin) / davon doch getroffen */
    uint32_t aw_on, aw_ticks;    /* W735: Treffer-Aufmerksamkeit ausgeloest / Ticks mit Aufmerksamkeit (rundum) */
    uint32_t pv_back[3];         /* W735: davon von hinten (Geschoss und Schuetze nie in der vorderen Haelfte, ohne Warnung): Geschosse / ausgewichen / getroffen */
    /* W804 Lage (LOC_BOT_AI §35), Messung gegen die Wahrheit des Weltbilds (nur Zaehler, keine Entscheidung), je Taktik-Takt im Gefecht (Ziel in eigener
     * Sicht, mindestens ein Gegner in Sicht und Reichweite einer feuerbereiten Waffe): Takte / ein Gegner in Reichweite lockt mich: Takte, davon Ziel = ein
     * Locker / >= 2 Gegner in Reichweite: Takte, davon Ziel = wenigste LP (exakt) / ... davon Ziel = groesste Bedrohung (Schaden je s auf mich, zielt) */
    uint32_t tw_n, tw_lock[2], tw_low[2], tw_thr[2];
    uint32_t cf_ticks;           /* W804: davon im Kreuzfeuer (>= 2 Gegner in ihrer Reichweite zielen auf mich bzw. locken mich, >= 60 Grad auseinander) */
    uint32_t ret_n, ret_die, ret_unn; /* W804: Rueckzuege (Beginn) / davon tot binnen BOT_SIT_RET_TICKS / unnoetig (Ziel unter halbem eigenem LP-Anteil, hoechstens
                                  * ein Gegner auf mir) */
    uint32_t die_n, die_late;    /* W804: Tode / davon ohne Rueckzug in den letzten BOT_SIT_RET_TICKS, aber >= 2 Gegner auf mir in den letzten 5 s */
    uint32_t sit_lost, sit_hold, sit_pick, sit_n; /* W804 Verhalten: Rueckzug aus der Lage (Kampf verloren) / LP-Rueckzug gehalten (Kampf gewonnen) / Zielwahl
                                  * nach Wert anders als ohne / Taktik-Takte mit Bedrohungsbild */
    /* W807 Stellung im Gefecht (bot_position.c bot_pos_count, je Taktik-Takt mit Ziel sichtbar und Gegner in Reichweite; Wahrheit des Weltbilds, nur Zaehler):
     * Takte / Summe Gegner, die mich in ihrer Reichweite sehen / Takte offen vor >= 2 / Takte mit >= 2 Gegnern in Reichweite / davon Ziel sieht mich, ein
     * weiterer nicht (Deckung gegen den zweiten) / Summe Hoehe ueber dem Ziel (m, mit Vorzeichen) / Takte >= 5 m ueber dem Ziel / Weg im Gefecht (m) /
     * Stellungswechsel (Stellungsziel springt > 60 m) / Summe Abstand zum Ziel (m) / Flanken-Takte / davon Ziel gebunden (zielt auf einen Verbuendeten) */
    uint32_t pq_n, pq_seen, pq_open2, pq_two, pq_cov2;
    int32_t pq_dh;
    uint32_t pq_hi, pq_mv, pq_shift, pq_dist, pq_flank, pq_flankb;
    uint32_t pq_sh_tgt, pq_sh_int; /* W807: davon Stellungswechsel mit neuem Ziel / mit neuer Absicht (gleiches Ziel) - der Rest kommt aus der Stellungswahl selbst */
    /* W809: Stellungswechsel aus der Stellungswahl selbst (gleiches Ziel, gleiche Absicht; eval_positions ordnet ein). Mechanismus pq_sc: gleiche Rasterzelle,
     * das Raster drehte mit (0) / der Mittelpunkt tc wanderte (1) / Anfahrt an-aus (2) / Baender anders, weil die Wirkreichweite der feuerbereiten Waffen
     * wechselte (3) / nur die Zahl der Baender (Kiting-Band) (4) / andere Rasterzelle bei gleichen Baendern (5). Abstand pq_hm: das bisherige Stellungsziel,
     * wie jeder Kandidat bewertet (ohne Haltevorteil), lag < 5 % (0) / < 20 % (1) / < 50 % (2) / >= 50 % (3) unter dem besten / war ungueltig (4) */
    uint32_t pq_sc[6], pq_hm[5];
    uint32_t pq_hd[6];           /* W809: Wechsel aus der Wahl nach dem Term, der am gehaltenen Punkt kippte: keiner (ein anderer wurde besser) (0) / Sicht zum Ziel
                                  * verloren (1) / Totwinkel-Faktor (bot_blind_factor) um > 0,15 (2) / weitere Gegner (3) / sonst - Wirkung, Weg, LP (4) / ungueltig (5) */
    uint32_t pq_lat;             /* W809: davon seitlich - Peilung vom Ziel zum neuen Stellungsziel > 20 Grad anders als zum bisherigen (sonst auf derselben Linie naeher/weiter) */
    uint32_t pq_at;              /* W809: Gefechts-Takte am Stellungsziel (<= 60 m, Absicht Angriff/Flanke) - Anteil Zeit in Stellung */
    uint32_t pq_rng[3];          /* W807: Takte, in denen die eigene Wirkung je LP-Anteil auf dem Abstand besser ist als heran (0) / weg (1) / sonst (2) - Kennzahl Entfernungswahl */
    uint32_t rg_n, rg_sum, rg_in, rg_out, rg_gm; /* W810: Stellungswahl mit Wunschentfernung: Takte / Summe Wunschentfernung (m) / davon >= 100 m naeher als jetzt /
                                  * >= 100 m weiter / Ziel mit beobachtetem Chaff und eigene Lenkwaffe bereit */
    /* W815 Waffenwahl (bot_wsel.c, LOC_BOT_AI §43; Messung nach der Tabelle, unabhaengig von w_wsel - nur Zaehler): Ticks im Kontakt (Ziel in Sicht, eine
     * Waffe mit Munition in Reichweite) / davon je Gruppe Haupt [0] / Neben [1]: eine andere Waffe der Gruppe (Munition, Reichweite) hat nach der Tabelle >= 1,5-fachen
     * Schaden je s (wirksamere Waffe zurueckgehalten) / aktive Waffe ausserhalb ihres wirksamen Bands (Tabelle < BOT_WS_LOW); je 10 Ticks gezaehlt */
    uint32_t ws_n, ws_better[2], ws_out[2];
    /* W815: Schuesse (Abgang im Bestand) mit Tabellenwert / davon ohne Chance (< BOT_WS_LOW) / davon frei (ohne Lock) / Patronen und Zyklus-Ticks dieser
     * Schuesse; Schuesse je Band (Bandgrenzen BOT_WS_BANDS) */
    uint32_t ws_shots, ws_low, ws_low_free, ws_low_rounds, ws_low_ticks, ws_band[8];
    uint32_t ws_hold, ws_hold_free, ws_hold_rel; /* W815 Verhalten: Ticks Feuer gehalten (keine Chance, bessere absehbar) / davon ohne Lock / Freigaben nach
                                  * BOT_WS_HOLD_MAX (kein Dauer-Halten) */
    uint32_t ws_chaff, ws_gm_low; /* W815: Zaehltakte (je 10 Ticks) mit wahrgenommenem Chaff am Ziel (chaff_seen) / Bewertungen einer Lenkwaffe mit Chaff-Abschlag (Waffenwahl) */
    uint32_t mp_toggle, mp_try, mp_ticks; /* W890 Greifen: Umschaltdruecke Manipulator / Griffe (Hauptwaffe im Betrieb) / Ticks in der Greif-Anfahrt */
    uint32_t cq_role[4];         /* W893 Conquest: Taktik-Takte je Rolle (BOT_CQ_*) */
    uint32_t pv_gm[3];           /* W918: davon Lenkwaffen (alle Klassen): Geschosse / ausgewichen / getroffen */
    uint32_t es_plan, es_screen; /* W918 Block 3: Taktik-Takte als Begleiter mit Einnehmer unterwegs / davon Abschirmpunkt gesetzt (w_escort) */
    uint32_t aw_int[BOT_INT_COUNT]; /* W918 Block 7: Feuer-Halt "arm" mit dem Ziel ausserhalb des Armbereichs (ohne Lock) je Absicht */
    uint32_t aw_mov, aw_face;    /* W918 Block 7: davon in Fahrt (>= 1 m/s) / mit Ausrichtwunsch im Stand (want_face) */
    uint32_t af_ticks, af_block, af_far; /* W918 Block 7: Ticks Kurs zum Ziel abgelenkt (w_armface) / Weg versperrt / Ablenkung zu gross */
} bot_counters;
/* W735: Gedaechtnis je anfliegendem Geschoss (Kandidat von proj_threat): wann der Bot es wahrgenommen hat (Reaktion ab da), was ein Mensch davon
 * gesehen haette (Klasse fuer die Messung), ob ausgewichen wurde; nach dem Vorbeiflug Treffer pruefen und zaehlen (bot_counters.pv_*) */
enum { BOT_PV_SEEN = 0, BOT_PV_WARN = 1, BOT_PV_BLIND = 2 };
#define BOT_PV_N 16
typedef struct bot_pv {
    uint32_t id;                 /* Geschoss-Kennung (bot_proj.id), gueltig nur mit used */
    uint8_t used, cls, dodged, skipped; /* cls: beste Klasse bisher (BOT_PV_*), dodged: Ausweichen begonnen, skipped: "geht vorbei" (kein Schritt) */
    uint8_t back;                /* bisher nie in der vorderen Haelfte (Kennzahl "von hinten") */
    uint8_t gm;                  /* W918: Lenkwaffe (bot_proj.guided) - Kennzahl "ausgewichene Lenkwaffen" */
    int last;                    /* letzter Tick als Kandidat (Vorbeiflug: 4 Ticks danach Treffer pruefen) */
    double perc_age;             /* Flugzeit, ab der der Bot es wahrnimmt (Reaktion ab da; 0 = ab dem Abschuss), < 0 = noch nicht wahrgenommen */
    double hp, dmg;              /* eigene LP im letzten Kandidaten-Tick, Schaden eines Treffers */
} bot_pv;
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
    double gs_ema, gs_ring[4];   /* W734 Schaltfolge: Tempo des Fahrers geglaettet (~1 s), Ring alle 10 Ticks (ausgefahren = steigt nicht mehr) */
    int gs_tick, gs_ri, gs_since, gs_life; /* W734: letzter Tick, Ringindex, Tick des letzten Gangwechsels, Leben (life_t0) */
    double gs_up_v, gs_fail[6];  /* W734: Tempo beim letzten Hochschalten; Tempo eines zurueckgenommenen Hochschaltens in Gang g (je Leben) */
    double gs_in[6];             /* W734: Tempo beim letzten Hochschalten in Gang g (Rueckschaltschwelle hoechstens stage_down x gs_in / stage_up) */
    int gs_up_g, gs_up_tick;     /* W734: Zielgang und Tick des letzten Hochschaltens (Pruefung 3 s) */
    int orbit_side;              /* Kreisbahn: +1/-1, 0 = keine */
    uint16_t known;              /* Gegner bekannt (Team-Weltbild) */
    uint16_t seen;               /* Gegner in eigener Sicht */
    int next_sense;
    bot_vec3 last_seen[BOT_MAX_VT];
    int last_seen_tick[BOT_MAX_VT];
    uint16_t obs_weapon[BOT_MAX_VT];
    uint16_t chaff_seen;         /* W810: Gegner, die ich (eigene Sicht) schon Chaff werfen sah - Lenkwaffe gegen sie (bot_range.c) */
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
    int park_wsum;               /* W734: Ausparken - Warte-Ticks in diesem Gedraenge (Summe, wird nicht durch kurzes Freiwerden zurueckgesetzt) */
    double pk_p0[BOT_MAX_VT][2], pk_p1[BOT_MAX_VT][2]; /* W734: Lage aller VTs (x, z) zu den letzten zwei Schnappschuessen (alle 10 Ticks) */
    int pk_t0, pk_t1;            /* W734: Tick der Schnappschuesse, -1 = keiner - Tempo der Nachbarn aus der Ortsaenderung statt vel je Tick */
    double dbg_face, dbg_head, dbg_speed; /* W696 DIAG: Soll-Ausrichtung/-Kurs/-Tempo des letzten Fahrbefehls (nur Spur, ohne Wirkung) */
    int dbg_nw, dbg_park;        /* W734 DIAG: Grund der Navigation (BOT_NW_*) und Ausparkzustand des letzten Fahrbefehls (nur Spur, ohne Wirkung) */
    int dbg_av;                  /* W891 DIAG: avoid() - Sperrgruende des direkten Kurses (Bits 1 Hindernis, 2 Nav-Feld, 4 Furt, 8 Sonde, 16 VT) x 100 + gewaehlter Versuch */
    int steer_until, steer_dir;  /* W690: Ausweichen durch Lenken bis Tick, Richtung (+1 rechts) */
    int dchk_until;              /* W690: Treffer-Pruefung nach einem Seitenschritt bis Tick (0 = keine) */
    double dchk_hp, dchk_dmg;    /* W690: LP beim Schritt, Schaden des Geschosses */
    int run_since;               /* W663: Tick, seit dem der VT laeuft (gestaffeltes Ausruecken) */
    double run_x, run_z;         /* W690: Lage beim Loslaufen (Startplatz, Ausparken) */
    int first_contact;           /* W696: Tick des ersten Kontakts in diesem Leben, -1 = noch keiner */
    double mar_path;             /* W732 Kennzahl: Fahrweg (m) dieses Lebens bis zum ersten Kontakt */
    int ap_run, ap_t1;           /* W814 Kennzahl Anfahrt: Loslaufen (run_since), dem die Zaehlung gilt / Tick des ersten Ziels in diesem Leben (-1 = keins) */
    int gs_up_pull;              /* W814: das letzte Hochschalten wird auf Zug geprueft (BOT_F_GEARPULL, bot_pilot.c stage_gear) */
    int rs_run, rs_st, rs_t1;    /* W806 Kennzahl: Loslaufen (run_since), dem die Wende-Zaehlung gilt / Bits 1 erster Fahrwunsch, 2 Kurs erreicht, 4 200 m /
                                  * Tick des ersten Fahrwunschs */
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
    /* W727 (#223) Neustart: eigenes Erleben (frueher Tod an der Ausrueck-Basis) und STANDBY-Plan - Teil des Blocks (Schnappschuss) */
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
    /* W731 Befehle (COMM, bot_comm.c, LOC_BOT_AI §23) - Fuehrer/Folger-Geruest: der Fuehrer ist ein Platz (Mensch ueber COMM; ein spaeterer
     * Laborversuch kann einen Bot als Fuehrer setzen, bot_order_set). Teil des Blocks (Schnappschuss). */
    int ord_leader;              /* Fuehrer (Platz) oder -1 = keiner (Missionsziele wie ohne Befehl) */
    int ord;                     /* BOT_ORD_* */
    int ord_wing;                /* Platz in der Formation des Fuehrers: Seite 0 links, 1 rechts ... */
    int ord_row;                 /* ... und Reihe auf dieser Seite (0 = vorn); W737: je Tick verdichtet, Seiten ausgeglichen (bot_squad_tick) */
    int ord_pt;                  /* W737: gewaehlter Sollpunkt-Kandidat (0 Formation, 1/2 naeher, BOT_ORD_PT_HOLD Abstand halten), -1 = neu
                                  * waehlen; gewaehlt alle BOT_ORD_PT_TICKS (bot_comm.c lead_point) */
    int ord_tgt;                 /* ATTACK: Ziel (Platz) oder -1 = keines (Kampf in Fuehrernaehe) */
    int ord_tick;                /* Tick des letzten Befehls, -1 = keiner */
    int ord_since;               /* Tick der Zuordnung zum Fuehrer */
    int ord_far_since;           /* Tick, seit dem der Fuehrer > BOT_ORD_FAR_M entfernt ist, -1 = nah */
    int ord_phase;               /* DISENGAGE: 0 = zur Basis, 1 = angekommen (weiter als BACKUP) */
    int ord_flags;               /* Bit 0 Hilferuf gemeldet (< 50 % LP), Bit 1 Wirkung des Befehls gezaehlt, Bit 2 Rueckweg-Ziel gesetzt,
                                  * Bit 3 Ankunft an der Basis gemeldet, Bit 4 seit dem Befehl einmal <= BOT_ORD_FAR_M am Fuehrer (aufgeschlossen) */
    int ord_seen;                /* ord_tick, den die Taktik zuletzt uebernommen hat (neuer Befehl -> Taktik sofort) */
    bot_vec3 ord_goal;           /* DISENGAGE: Ziel (naechste eigene Basis bzw. eigener Startpunkt) */
    /* W805 Nahkampf (bot_melee.c, LOC_BOT_AI §36): Phase (BOT_MEL_*), Ziel (Platz), Beginn der Phase, Sperre bis (Tick), Slot der Nahkampfwaffe,
     * Tick, seit dem das Ziel zu mir gedreht ist (-1 = nicht), Seite der Anfahrt um das Ziel (+1/-1) */
    int mel_phase, mel_tgt, mel_t0, mel_cool, mel_slot, mel_turn, mel_side;
    /* W735 Wahrnehmung anfliegender Geschosse (bot_evade.c, LOC_BOT_AI §28) - Teil des Blocks (Schnappschuss) */
    bot_pv pv[BOT_PV_N];
    /* W735 Treffer-Aufmerksamkeit (Profil aware_*): eigene LP des letzten Ticks, Treffer in Folge, letzter Treffer, Fenster [aw_from, aw_until) rundum */
    double aw_hp;                /* < 0 = noch unbekannt */
    int aw_hits, aw_last, aw_from, aw_until;
    /* W804 Lage (bot_threat.c, LOC_BOT_AI §35): Absicht des letzten Taktik-Takts (Rueckzug-Beginn), Tick des letzten Rueckzug-Beginns, letzter Tick mit
     * >= 2 Gegnern auf mir (Messung); Kampfbilanz des letzten Takts (Hysterese des Lage-Rueckzugs) */
    int sit_int, sit_ret_t0, sit_eng2;
    int sit_lage;                /* W804: der laufende Rueckzug kommt aus der Lage (endet frueh, wenn die Kampfbilanz wieder offen ist) */
    double sit_m;
    int measure;                 /* W813: Labor-Messung Stellung an (Host: loc_bots_diag; Ersatzwelt S72/S74) - bot_pos_count (W807) und der bisherige
                                  * Stellungspunkt als Messkandidat (W809, pq_hm/pq_hd). 0 (bot_init) = aus: die Messung kostete im Spiel KI-Zeit
                                  * (bot_selftest S10 p95 bester Wert ~+10 %) und wirkt auf keine Entscheidung */
    /* W807 Messung Stellung (bot_pos_count): Lage beim letzten Gefechts-Takt (Weg), letztes Stellungsziel (Wechsel), Tick dieses Takts (0 = keiner) */
    double pq_x, pq_z, pq_gx, pq_gz;
    int pq_t, pq_tgt, pq_int; /* + Ziel und Absicht dieses Takts (Ursache eines Wechsels) */
    /* W809 letzte Stellungswahl (eval_positions): Tick, Ziel, Rasterzelle (Band x Winkel, -2 = bisherige Stellung), Anfahrt, Zahl der Baender, Rumpfgier und
     * Mittelpunkt; Ursache des letzten Wechsels (Index in pq_sc + 1, 0 = kein Wechsel) */
    int ep_t, ep_tgt, ep_cell, ep_far, ep_nb, ep_cause, ep_hm, ep_lat, ep_icpt;
    int ep_g0, ep_hd, ep_los;    /* W809: ep_g0 = Tick, seit dem das Stellungsziel steht (letzter Wechsel > BOT_HOLD_R bzw. neues Ziel) - Haltezeit auf dem Weg */
    double ep_raw, ep_bf, ep_in, ep_in2; /* W809 Messung: Terme der Wahl im letzten Takt */
    double ep_tyaw, ep_tcx, ep_tcz, ep_band0;
    /* W815 Waffenwahl (bot_wsel.c): Feuer halten seit (Tick, -1 = nicht) auf welches Ziel, zuletzt gehalten (Tick); letzte Freigabe nach BOT_WS_HOLD_MAX
     * (Tick). Chaff am Gegner nimmt chaff_seen wahr (W810, bot_sense.c, eigene Sicht) */
    int ws_hold_t0, ws_hold_tgt, ws_hold_last, ws_rel_t;
    /* W890 Capture the Container (bot_ctc.c): Rolle dieses Takts (BOT_CTC_*), Ziel der Rolle, Tick der Rollenwahl */
    int ctc_role;
    bot_vec3 ctc_goal;
    int ctc_t;
    int ctc_wait;                /* W890: Holer wartet vor der gegnerischen Verteidigung seit Tick (0 = nicht) */
    int ctc_hold;                /* W890: Holer haelt in diesem Takt (wartet auf Begleiter) */
    /* W893 Conquest (bot_cq.c): Rolle dieses Takts (BOT_CQ_*), Rollenbasis (Spiel-Basisindex + 1, 0 = keine; zugleich bisheriges Ziel fuer die
     * Haltewahl), Ziel der Rolle, Tick der Rollenwahl */
    int cq_role, cq_tgt;
    bot_vec3 cq_goal;
    int cq_t;
    int es_on;                   /* W918 Block 6: Abschirmpunkt in diesem Taktik-Takt gesetzt (1/0) - nur Messung (LOCBOT-FIGHT2 esk=) */
    int af_side, af_until;       /* W918 Block 7: Seite der Kursablenkung zum Ziel (w_armface, +-1, 0 = keine) und Tick, bis zu dem sie gilt (Hysterese) */
    /* W890 Greifen (bot_manip.c): Sperre nach einem Umschaltdruck (Ticks), Ziel-Container + 1 (0 = keiner), Tick des letzten Griffs (Fire-Flanke),
     * Suchdurchgaenge ohne Anzeige (der Armwinkel wird je Durchgang versetzt) */
    int mp_cool, mp_cont, mp_fire_t, mp_miss;
    int mp_back;                 /* W890: Suchlauf - 1 = faehrt zurueck an den Anfang (nach einem Durchgang ohne Anzeige) */
    int mp_still_n;              /* W890: Ticks in Folge im Stand (die Hand laeuft dem Ziel geglaettet nach, FUN_0008E800 x 0,3 je Tick) */
    int mp_lamp_t;               /* W890: Tick der letzten Anzeige "greifbar" (danach kurz halten: die Anzeige flackert an der Containerkante) */
    int mp_tries;                /* W890: Griffe in diesem Suchdurchgang (nach MP_TRIES ohne Erfolg: neuer Durchgang mit versetztem Winkel) */
    int mp_stall;                /* W890: Ticks ohne Fahrt im Suchdurchgang (baulich blockiert: Durchgang endet, Labor g5_C0V5L 112 s fest) */
} bot_state;

/* ------------------------------------------------------------------ W731 Befehle an verbuendete Bots (COMM1-4, bot_comm.c) */
enum { BOT_ORD_NONE = 0, BOT_ORD_BACKUP = 1, BOT_ORD_ATTACK = 2, BOT_ORD_DISPERSE = 3, BOT_ORD_DISENGAGE = 4 };
#define BOT_ORD_FAR_M 800.0         /* Zuordnung endet, wenn der Fuehrer laenger als BOT_ORD_FAR_TICKS weiter weg ist */
#define BOT_ORD_FAR_TICKS 600       /* 30 s - zaehlt erst, wenn der Bot seit dem Befehl einmal aufgeschlossen hat (<= BOT_ORD_FAR_M) */
#define BOT_ORD_ROUTE_TICKS 1800    /* Anfahrt: schliesst ein Bot binnen 90 s nach dem Befehl nicht auf, endet die Zuordnung */
#define BOT_ORD_BEHIND_M 60.0       /* BACKUP: Formation 60 m hinter ... */
#define BOT_ORD_SIDE_M 70.0         /* ... und 70 m seitlich vom Fuehrer */
#define BOT_ORD_SPREAD_M 160.0      /* DISPERSE: Abstand zum Fuehrer (links/rechts) */
#define BOT_ORD_ROW_GAP_M 8.0       /* W737: Reihenabstand je Seite = 6 Rumpfradien (drei VT-Breiten) + 8 m, r = 7 m -> 50 m ... */
#define BOT_ORD_ROW_LAT 0.5         /* ... BACKUP: jede Reihe so weit nach hinten und halb so weit nach aussen (Keil) */
#define BOT_ORD_PT_WALL_M 2.0       /* W737: Sollpunkt und Linie Fuehrer -> Sollpunkt: kein Gebaeude naeher als 2 m */
#define BOT_ORD_PT_HOLD 3           /* W737: ord_pt - kein Formationspunkt gueltig, Abstand zum Fuehrer halten */
#define BOT_ORD_PT_TICKS 10         /* W737: Sollpunkt-Kandidat alle 0,5 s neu waehlen (je Bot versetzt) */
#define BOT_ORD_ARC_RAD 0.45        /* W737: DISPERSE: jede Reihe 0,45 rad (26 Grad) weiter nach hinten auf dem Faecher, Radius + Reihenabstand */
#define BOT_ORD_LEASH_M 450.0       /* ATTACK ohne Ziel/DISPERSE: eigenstaendig kaempfen, aber hoechstens so weit vom Fuehrer */
#define BOT_ORD_HELP_HP 0.5         /* Hilferuf ("requesting disengage") unter diesem LP-Anteil */
/* Ereignisse eines Befehls-Ticks (Rueckmeldung beim befehlenden Spieler; spaeter F2: Ereignis -> Funkspruch) */
enum { BOT_EV_COPY = 1,             /* Bot bestaetigt den Befehl (ord) */
       BOT_EV_ALL_ASSIGNED,         /* kein freier Bot: alle verbuendeten Bots gehoeren anderen Fuehrern */
       BOT_EV_NO_UNITS,             /* kein verbuendeter Bot im Spiel */
       BOT_EV_HELP,                 /* Bot unter Fuehrung < 50 % LP: "requesting disengage" (einmal je Zuordnung) */
       BOT_EV_LOST,                 /* Zuordnung endet: Fuehrer zu lange zu weit weg */
       BOT_EV_RELEASED,             /* Zuordnung endet: Fuehrer zerstoert/ausgestiegen bzw. Bot zerstoert */
       BOT_EV_ARRIVED,              /* DISENGAGE: Basis erreicht, Bot kehrt zum Fuehrer zurueck */
       BOT_EV_COUNT };
typedef struct bot_comm_ev { int kind, leader, bot, ord, n; } bot_comm_ev; /* n: BOT_EV_COPY - Zahl der Bots dieses Befehls (W737) */
#define BOT_COMM_EV_MAX 24
/* Gemeinsamer Befehlszustand aller Bots eines Rechners (Block ohne Zeiger, Teil des Schnappschusses zusammen mit den bot_state):
 * Flankenerkennung der COMM-Knoepfe je Platz und die Ereignisse des zuletzt verarbeiteten Ticks. */
typedef struct bot_squad {
    uint32_t magic, version;
    int64_t tick;                /* zuletzt verarbeiteter Tick, < 0 = keiner */
    uint8_t prev[BOT_MAX_VT];    /* COMM-Bits (Bit 0..3 = COMM1..4) je Platz im zuletzt verarbeiteten Tick */
    int n_ev;
    bot_comm_ev ev[BOT_COMM_EV_MAX];
    uint32_t n_cmd, n_ev_kind[BOT_EV_COUNT]; /* Zaehler (nur Zahlen): Befehle mit Bot-Kanal, Ereignisse je Art */
} bot_squad;
/* Eingang je Befehls-Tick: Saetze aller Plaetze aus dem letzten verrechneten Spieltick (im Spiel: Puffer des Ticks, auf allen Rechnern gleich) */
typedef struct bot_squad_in {
    uint16_t humans;             /* Plaetze, die befehlen duerfen (Menschen) */
    bot_cmd cmd[BOT_MAX_VT];     /* Satz je Platz (Knopf-Bits 10..13 COMM1..4, Byte 8 Bits 4..7 Tuner-Raste) */
    int lock[BOT_MAX_VT];        /* Lock-Ziel je Platz (Spielzustand), -1 = keines */
} bot_squad_in;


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
/* W804 Lage (bot_threat.c, LOC_BOT_AI §35) */
#define BOT_SIT_RET_TICKS 400      /* Messung: Tod so kurz nach einem Rueckzug-Beginn = Rueckzug zu spaet/erfolglos; Tod ohne Rueckzug so lange davor */
#define BOT_SIT_ENG_TICKS 100      /* Messung: ">= 2 Gegner auf mir" so kurz vor dem Tod */
#define BOT_SIT_CROSS 1.0472       /* Kreuzfeuer: zwei Gegner auf mir mindestens 60 Grad auseinander (von mir aus) */
#define BOT_SIT_LOST 1.5           /* Lage-Rueckzug ab Kampfbilanz 1,5 (w_sit 1) ... */
#define BOT_SIT_LOST_W 2.0         /* ... + 2,0 x (1 - w_sit): Ass 1,8, Veteran 2,5 */
#define BOT_SIT_END 0.6            /* Lage-Rueckzug endet unter 0,6 x Verloren-Schwelle (Hysterese) */
#define BOT_SIT_W_LOCK 1.2         /* Bedrohungsbild: Anteil seines Feuers auf mir - lockt mich (im Blick) 1,2, zielt auf mich 1 ... */
#define BOT_SIT_W_REACH 0.3        /* ... im Blick, Arm woanders, erreicht mich mit dem Arm 0,3 (kein Verbuendeter im Visier), abgewandt 0,15, auf einen
                                    * Verbuendeten 0,1; nur Position (Radar) 0,5 bzw. mit Warnton 0,7, geteilt durch naehere Verbuendete */
#define BOT_SIT_W_BASE 0.15        /* Grundwert eines Ziels (x Vorannahme seines Schadens): er wird jemanden bekaempfen */
#define BOT_SIT_PICK_MAX 4.0       /* Wertabstand der Zielwahl hoechstens 4 (Ziel mit einem Viertel des besten Werts) ... */
#define BOT_SIT_PICK_DEAD 1.2      /* ... und erst ueber 1,2 wirksam (kleine Unterschiede entscheiden Abstand, Lock-Kandidat, Fokus, Flaeche) */
#define BOT_SIT_HOLD 0.7           /* LP-Rueckzug halten unter Kampfbilanz 0,7 x w_sit (Gegner schwaecher) */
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
/* W803: 1 = die KI kann diese Waffe abfeuern (nutzbar und mit Magazin). Waffen ohne Magazin (wepdat Magazin 0: Energie-/Nahkampfwaffen
 * Cut-B, Bang-N, Shld-B, 205-PT, 22b-PT, Stun-R) feuert want_fire nie (sl->mag <= 0) - die Waffenwahl schaltet sie nicht aktiv (sonst lag
 * die Nebenwaffe still, Labor W803: bis 850 s je Mission) und die eigene Wahl nimmt sie nicht. Ein Nahkampfmodell fehlt (LOC_BOT_AI §34). */
int bot_wcaps_firable(const bot_weapon_caps *wc);
/* W662: Waffensatz passend zum Archetyp des VT aus seinen erlaubten Waffen (LOC_BOTS_VERHALTEN §2/§3): out[0..2]
 * Hauptwaffen, out[3..5] Nebenwaffen (Index in bot_map.weapon, BOT_NONE = leer); n_main/n_sub = hoechstens belegte
 * Slots je Block. Rueckgabe: Zahl der gewaehlten Slots. Nur Klassen/Faehigkeitswerte, keine Waffen-IDs. W803: mit BOT_VD_FIXED
 * stehen die festen Waffen in ihrem Slot (zaehlen fuer n_main/n_sub mit), freie Slots nur aus vt.pick; Gewicht prueft der Aufrufer. */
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

/* W731 Befehle (bot_comm.c, LOC_BOT_AI §23) */
void bot_squad_init(bot_squad *q);
/* Tuner-Raste (0..15, Satz-Byte 8 Bits 4..7) -> Kanal 1..5 wie die LoC-Tabelle FUN_00070840 (0,1,2,3,4,3,2,1,0,1,2,3,4,3,2,1, plus 1). */
int bot_comm_channel(int raste);
/* Ein Befehls-Tick (genau einmal je tick; wiederholter tick tut nichts): Zuordnungen beenden (Fuehrer tot/weg/zu weit, Bot tot), dann
 * COMM-Flanken der Menschen nach Platznummer: Kanal 4 = der naechste, Kanal 5 = alle verfuegbaren verbuendeten Bots (frei oder schon
 * diesem Menschen folgend; W737). Wer zuerst befiehlt, fuehrt; ein von einem anderen Menschen gefuehrter Bot bleibt bei ihm. Danach
 * Formationsplaetze je Fuehrer verdichten. w = Weltbild (vt[] aller Plaetze, Basen), bots[] = alle Bots dieses Rechners. Ereignisse in
 * q->ev. Rueckgabe: Zahl der Ereignisse. */
int bot_squad_tick(bot_squad *q, bot_state *const *bots, int n_bots, const bot_world *w, const bot_map *map,
                   const bot_squad_in *in, int64_t tick);
/* Befehl direkt setzen (Fuehrer/Folger-Geruest; Laborversuch "feste Zweiergruppe" - im Spiel nicht eingeschaltet). leader < 0 beendet.
 * wing/row: Formationsplatz (Seite 0/1, Reihe), gilt nur beim Wechsel des Fuehrers. */
void bot_order_set(bot_state *s, int leader, int ord, int wing, int row, int tgt, int64_t tick);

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

/* ---- W921 BOT-WEAPONS (LOC_BOT_AI §53) ---- */
/* DIAG (nur Labor-Ausgabe, kein Bot-Zustand, ohne Einfluss auf das Verhalten): Kontakt-Ticks je Feuerlage (BOT_FS_FIRE bzw. Haltegrund BOT_HOLD_* /
 * BOT_FS_*), locked 0 = ohne Lock auf das Ziel, 1 = gelockt; BOT_FS_COUNT Eintraege, NULL fuer einen ungueltigen Platz (bot_fire.c) */
const uint32_t *bot_w921_khold(int platz, int locked);
/* DIAG (nur Labor-A/B, loc_bots_ab_w921): W921-Bausteine (Bitmaske BOT_W921_*) je Seite gegenueber dem Standard umschalten; 0/0 = Standard (bot_wsel.c) */
void bot_w921_lab(unsigned tog_side0, unsigned tog_side1);
/* W918 Block 9 DIAG (nur Gefechtslabor loc_bots_duel, Standard 0): != 0 = Anfahrt - bot_think faehrt ohne Feuer, Zielen und Ausweichen auf den
 * naechsten lebenden Gegner zu (Weltbild aller VTs, nur Labor). Der Glue setzt den Wert je Spieltick fuer alle Bots gleich (deterministisch). */
extern int bot_lab_duel_hold;
uint32_t bot_w921_used(int platz); /* DIAG (W921 Block 2): Abfragen, in denen ein W921-Baustein bei diesem Platz wirkte (Seitenbeleg im Labor) */
