/* bot_internal.h - W661 BOT-AI: gemeinsame Hilfen der Schichten (nicht Teil der Schnittstelle). */
#pragma once
#include "bot_api.h"
#include <math.h>
#include <string.h>

#define BOT_MAGIC 0x42544149u /* "BTAI" */
#define BOT_STATE_VERSION 12u /* W727: Neustart-Gedaechtnis (life_*, rsp_*), Chaff-Zaehler je Ursache; W723: Stellung (weave_flank, Zaehler pos_.., ret_.., weave_flank), Profil w_pos; W691: Teamtaktik (team_focus/team_role/leash/cohes_ticks), Profil w_team/dodge_margin/jitter, skip_id; W702: W698 + W699 zusammengefuehrt; W699: Rumpf-Gier des letzten Ticks (hull_prev) statt aim_i; W698: Ebenen/Bereichsgraph (path_rg, path_lay, lay, fine_tl); W696: besuchte Basen (base_seen); W696: Erstkontakt, Pendeln, Drehen im Stand (Zaehler); W668: Geschossliste, Zaehler threats/dodges_proj; Drehen im Stand (turn_since); W685: Feuerlage fstate;
                               * W690: Ausweich-Zaehler (blind/Seite/blockiert), Kontakt, Festgefahren-Zeit, Referenz-Profil */

/* Zufallszwecke (bot_rand zweck) */
enum { BR_AIM_X = 1, BR_AIM_Y, BR_EVADE_DECIDE, BR_EVADE_TIME, BR_EVADE_SIDE, BR_ZIG, BR_PICK, BR_FLANK_SIDE,
       BR_START, BR_REACT, BR_BURST, BR_SNIPE, BR_TACTIC, BR_LOADOUT, BR_THREAT, BR_HOLD, BR_RESPAWN /* W727 */ };

/* Klassen-Schwellen (LOC_BOTS_VERHALTEN.md §2.2 / Datenblatt Kap. 4/5) - nur Hinweis, nie VT-/Waffen-IDs */
#define BOT_T_SNIPER_V 700.0       /* Haupt, direkt, v >= -> Scharfschuetzengewehr */
#define BOT_T_RAIL_V 1000.0
#define BOT_T_ARTY_G 10.0          /* Steilfeuer: Schwerkraft >= */
#define BOT_T_MG_BURST 8           /* Schuss je Salve >= -> MG */
#define BOT_T_ASSAULT_BURST 3
#define BOT_T_SALVO_PROJ 4
#define BOT_T_MLR_PROJ 8
#define BOT_T_FLAME_R 80.0
#define BOT_T_MELEE_R 220.0
#define BOT_T_FAST_V 23.0          /* VT schnell */
#define BOT_T_VFAST_V 29.5
#define BOT_T_LIGHT_HP 2600.0
#define BOT_T_HEAVY_HP 3400.0
#define BOT_T_ROBUST_HP 4600.0
#define BOT_FORD_DEFAULT 10.2
#define BOT_HIT_R 7.0              /* Trefferradius Referenzziel (m) */
#define BOT_FLANK_HOLD_MAX 600     /* W662: Feuer halten in Waffenreichweite (Flankieren), dann schiessen; W685: 60 s -> 30 s und nur, solange
                                    * die Flanke vorankommt (Lauf AV0: Seite 0 hielt 23 % der Lebenszeit Feuer fuer die Flanke, Nutzer 1.12.:
                                    * "sehr passiv") */
#define BOT_FLANK_STALL 160        /* W685: Winkel zur Nase des Ziels 8 s nicht groesser geworden -> Flanke gescheitert, schiessen */
#define BOT_PROGRESS_TICKS 200     /* W685: Fortschrittswaechter - Fenster (10 s) */
#define BOT_PROGRESS_MIN 8.0       /* W685: Mindestweg im Fenster (m), sonst festgefahren */
#define BOT_ENGAGE_FEAR0 0.6        /* W696: Gewicht des erlittenen Schadens in der Stellungswahl bei vollen LP (+ Angst bei Verlust) */
#define BOT_LOCK_WAIT 20          /* W717: Ticks Kontakt ohne Lock, bis ungelenkte Waffen frei schiessen und gelenkte in der Waffenwahl
                                   * zurueckfallen (Spiel: Kandidat gilt 40 Ticks, Druck sperrt 18 Ticks - ein erreichbarer Lock steht nach ~0,5 s) */
#define BOT_DODGE_MIN_DMG 150.0    /* W690: Seitenschritt erst ab diesem Schaden je Treffer (Kanone/Rakete/Granate; MG-Kugel 10-60) */
#define BOT_REF_CROSS 10.0         /* Quergeschwindigkeit Referenzziel fuer r_eff (m/s) */
#define BOT_JINK_ACC 2.5
#define BOT_GUIDED_SPEEDUP 3.0      /* mittlere Raketengeschwindigkeit / Startwert (Platzhalter, W660 misst) */           /* Querbeschleunigung eines ausweichenden Ziels (m/s^2) */

static double bclamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
static double bmin(double a, double b) { return a < b ? a : b; }
static double bmax(double a, double b) { return a > b ? a : b; }
static int iclamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static double dist2d(bot_vec3 a, bot_vec3 b) { return bot_hypot2(b.x - a.x, b.z - a.z); }
static double bearing(bot_vec3 from, bot_vec3 to) { return bot_atan2(to.x - from.x, to.z - from.z); }

/* W691 Teamtaktik (bot_team.c): Rollen und gemeinsames Lagebild je Taktik-Takt (Stapel, aus Weltbild + Karte) */
enum { BOT_ROLE_POINT = 0, BOT_ROLE_SUPPORT, BOT_ROLE_ARTY, BOT_ROLE_SNIPER, BOT_ROLE_N };
typedef struct bot_team {
    int valid;                   /* Teamtaktik aktiv (Profil w_team > 0, BOT_F_TEAM, Seite bekannt) */
    double w;                    /* Gewicht (Profil w_team) */
    int focus;                   /* Fokusziel des Teams (Platz) oder -1 */
    int protect;                 /* Gegner, der einen angeschlagenen Verbuendeten bedraengt, -1 */
    int engaged[BOT_MAX_VT];     /* je Gegner: Verbuendete, die ihn sichtbar binden (Arm auf ihn bzw. er auf sie) */
    int binder[BOT_MAX_VT];      /* je Gegner: Verbuendeter, zu dem er gedreht ist und der ihn bindet, -1 */
    int n_ally;                  /* lebende Verbuendete mit mir */
    double cx, cz;               /* Schwerpunkt */
} bot_team;

/* Kontext eines bot_think-Aufrufs (Stapel, nie gespeichert) */
typedef struct bot_ctx {
    bot_state *s;
    const bot_world *w;
    const bot_map *m;
    int64_t tick;
    const bot_own *own;
    const bot_vt_caps *me;
    double speed;                /* eigene Bodengeschwindigkeit (m/s) */
    int has_target;
    bot_vec3 tpos, tvel;
    double tdist, tbear, tyaw;   /* Distanz, Peilung zum Ziel, Rumpfgier des Ziels */
    const bot_vt_caps *tcaps;
    double t_hp_est;             /* geschaetzte LP (grob) */
    int t_seen;                  /* eigene Sichtlinie */
    double t_elev;               /* W717: Hoehenwinkel zur Zielmitte (Waffenhoehe -> Zielhoehe), Bezug fuer den Lock-Kegel */
    int t_firing_at_me;
    /* Fahrbefehl (von Taktik/Ausweichen, umgesetzt vom Fahrer) */
    double want_heading;         /* Ziel-Gier der Fahrt */
    double want_speed;           /* m/s (negativ = rueckwaerts) */
    double want_face;            /* Rumpf zur Richtung drehen, wenn want_speed ~ 0 (> 9 = egal) */
    int dodge;                   /* Seitenschritt: -1 links, +1 rechts, 0 nein */
    int chaff;
    /* Zielen/Feuer */
    double aim_yaw, aim_pitch;   /* Soll (Welt) */
    double aim_true;             /* W663: Haltepunkt (Welt-Gier) ohne Profil-Streuung - Bezug fuer die Feuerfreigabe */
    double lead_m;               /* W663: Vorhalt-Ablage (m) des Haltepunkts zur Zielmitte */
    int aim_valid;
    int fire_main, fire_sub;
    int aim_slot;                /* W719: Slot der Zielwaffe (nach ihr steht der Arm-Nick), -1 = keine */
    int want_lock;
    int why;                     /* W685: letzter Haltegrund aus want_fire (BOT_HOLD_*) */
    int want_scope;
    int fine;                    /* W663: Feinplaner fuehrt (Ausweichen mit kleinem Abstand) */
    int nav_active;              /* W685: bot_nav_steer will zum Ziel (nicht angekommen; auch Ausrichten im Stand/Warten) */
    int convoy;                  /* W663: Kolonne - Verbuendeter, dem ich folge (Ausweichen ignoriert ihn), -1 = keiner */
    int avoid_hold;              /* W696: avoid() - direkter Kurs nur durch einen VT versperrt, kurz warten statt weit herumdrehen */
    bot_team team;               /* W691: Lagebild dieses Taktik-Takts (nur in bot_tactic_update gefuellt) */
} bot_ctx;

/* bot_caps.c */
void bot_caps_compute(bot_map *m);
double bot_t_flight(const bot_weapon_caps *wc, double d);
double bot_p_hit(const bot_weapon_caps *wc, double d, double v_cross, double lead, double aim_err, double v_self,
                 double hit_r);
int bot_ballistic_pitch(double v, double g, double d, double h, int high, double *pitch);

int bot_ford_ok(const bot_ctx *c, double x, double z); /* W663 bot_nav.c: gelernte Watttiefe */
/* bot_fine.c (W663) */
void bot_fine_build(bot_map *m);
int bot_fine_rep(const bot_map *m, double x, double z, double r, double *rx, double *rz); /* W696: Platz fuer einen VT im Quadrat -> Punkt */
int bot_fine_needed(const bot_ctx *c, bot_vec3 toward);
int bot_fine_steer(bot_ctx *c, bot_vec3 toward, int tl, double *heading); /* W698: tl = Lage des Ziels */
int bot_fine_nlay(const bot_map *m, int k);                    /* W698: Lagen der Zelle (1/2) */
const uint8_t *bot_fine_clr(const bot_map *m, int l);         /* W698: Freiraum der Lage */
int bot_fine_step(const bot_map *m, int k, int l, int n);      /* W698: Lage in Nachbarzelle n bei ebener Weiterfahrt, -1 = Absatz */
int bot_fine_lay(const bot_map *m, double x, double z, double y); /* W698: Lage am Punkt fuer die Hoehe y */
double bot_fine_floor(const bot_map *m, int k, int l);         /* W698: Bodenhoehe der Zelle in Lage l */
double bot_fine_free(const bot_map *m, int l, double x, double z, double yaw, double maxd, double half_w); /* W698: freie Strecke voraus */
double bot_fine_room(const bot_map *m, int l, double x, double z, double r); /* W698: groesster Freiraum im Umkreis (halbe Gangbreite) */
int bot_fine_clear(const bot_map *m, int l, bot_vec3 a, bot_vec3 b, double half_w); /* W698: gerade Linie fuer einen VT frei */
int bot_occ_frac(const bot_map *m, double x, double z, double r); /* Prozent belegter Rasterzellen im Quadrat */

/* bot_sense.c */
double bot_ground(const bot_map *m, double x, double z);
void bot_sense_update(bot_ctx *c);
int bot_enemy(const bot_ctx *c, int i);
int bot_ally(const bot_ctx *c, int i);
double bot_rel_angle(double from_yaw, bot_vec3 from, bot_vec3 to); /* |Winkel| zwischen Gier und Peilung */
double bot_blind_factor(const bot_vt_caps *tc, double alpha, double omega, double alpha_me);
int bot_friend_in_line(const bot_ctx *c, bot_vec3 target);
int bot_near_cover(const bot_map *m, bot_vec3 p, double radius);

/* bot_nav.c */
void bot_nav_build(bot_map *m);
int bot_nav_cell(const bot_map *m, double x, double z, int *ci, int *cj);
bot_vec3 bot_nav_center(const bot_map *m, int ci, int cj);
int bot_nav_passable(const bot_map *m, int mclass, double x, double z);
void bot_nav_steer(bot_ctx *c, bot_vec3 goal, double speed, double arrive_r);
void bot_nav_stuck_check(bot_ctx *c, int moving);
int bot_building_hit(const bot_map *m, double x, double z, double r);

/* bot_tactic.c */
void bot_tactic_update(bot_ctx *c);
void bot_tactic_move(bot_ctx *c);
double bot_dmg_rate(const bot_map *m, const bot_vt_caps *att, const bot_wslot *slots, int n_slots,
                    const bot_vt_caps *tgt, double d, double v_cross, double lead, int seen);

/* bot_team.c (W691) */
int bot_team_role(const bot_map *m, int vt_type, const bot_wslot *slots); /* slots = eigene Waffen, 0 = nur Typ (Verbuendete) */
void bot_team_update(bot_ctx *c);
double bot_team_cross(const bot_ctx *c, int e, bot_vec3 cand);
double bot_team_sep(const bot_ctx *c, int e, bot_vec3 cand);
double bot_team_leash(bot_ctx *c, double ox, double oz, double ux, double uz);
int bot_team_crossfire(const bot_ctx *c, int e);

/* bot_fire.c */
void bot_fire_select(bot_ctx *c);
void bot_fire_decide(bot_ctx *c);
int bot_slot_rounds(const bot_wslot *sl, const bot_map *m);

/* bot_ammo.c */
double bot_ammo_scarcity(const bot_ctx *c, int slot);
double bot_ammo_factor(const bot_ctx *c, int slot);
/* W668: halber Oeffnungswinkel (rad), in dem das Spiel ein Ziel als Lock-Kandidaten im Fadenkreuz fuehren duerfte (Schaetzung ohne VT+0x384) */
double bot_lock_cone(const bot_vt_caps *tc, double dist);
int bot_lock_wait_over(const bot_ctx *c);
void bot_ready_slots(const bot_ctx *c, bot_wslot out[BOT_WSLOTS]);
int bot_slot_ready(const bot_ctx *c, int k);
double bot_ammo_surplus(const bot_ctx *c, int slot); /* W668 */
int bot_ammo_worth(const bot_ctx *c, int slot);
void bot_ammo_reload(bot_ctx *c, bot_cmd *out);

/* bot_evade.c */
void bot_evade_update(bot_ctx *c);
int bot_dodge_room(const bot_ctx *c, int dir, double lat_m); /* W690: Platz fuer einen Seitenschritt (+1 rechts, -1 links) */

/* bot_pilot.c */
int bot_pilot_startup(bot_ctx *c, bot_cmd *out);
void bot_pilot_switches(const bot_ctx *c, bot_cmd *out);
void bot_pilot_drive(bot_ctx *c, bot_cmd *out);
double bot_bal_lever(const bot_vehicle_model *vm, double v); /* W702: erlaubter Drehhebel-Anteil L(v) (Gleichgewicht) */
double bot_bal_speed(const bot_vehicle_model *vm, double k);  /* W702: hoechstes v mit v <= k x L(v) (k = Bogentempo bei vollem Hebel) */
void bot_pilot_aim(bot_ctx *c, bot_cmd *out);
void bot_pilot_weapons(bot_ctx *c, bot_cmd *out);
void bot_eject_wreck(bot_ctx *c, bot_cmd *out); /* W691: Ausstieg nach der Zerstoerung (Fenster ~100 Ticks) */
void bot_eject_alive(bot_ctx *c, bot_cmd *out); /* W691: Ausstieg vor der Zerstoerung nur mit Nutzen */
void bot_respawn_track(bot_ctx *c); /* W727: Leben und fruehen Tod an der Ausrueck-Basis erfassen (je KI-Tick, vor dem Ausstieg) */
