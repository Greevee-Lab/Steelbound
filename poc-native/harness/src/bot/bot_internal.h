/* bot_internal.h - W661 BOT-AI: gemeinsame Hilfen der Schichten (nicht Teil der Schnittstelle). */
#pragma once
#include "bot_api.h"
#include <math.h>
#include <string.h>

#define BOT_MAGIC 0x42544149u /* "BTAI" */
#define BOT_STATE_VERSION 39u /* W938 Block 2: Profil ohne w_strafe/w_lowret/w_escfight/w_strafe_cov, Zustand ohne strafe_side/strafe_until, Zaehler ohne
                               * sf_cov/sf_covn/sf_ticks/sf_block/lr_n/ef_ticks/sf_why (LOC_BOT_AI §54); W938: verworfene Bausteine entfernt - Profil ohne w_esc_eng/w_esc_near/w_path_thr/w_af_notake, Zustand ohne es_tk, Zaehler ohne
                               * es_eng/pt_plan/pt_hit/rg_w921/rg_w921_why/hz_tk/hz_anf/hz_nr (LOC_BOT_AI §54); W918 Block 8: Profil w_af_notake; W918 Block 7: Profil w_armface, Zustand af_side/af_until, Zaehler aw_int/aw_mov/aw_face/af_ticks/af_block/af_far; W918 Block 6: Profil w_esc_eng/w_esc_near/w_path_thr, Zustand es_on/es_tk, Zaehler es_eng/pt_plan/pt_hit; W918 Block 3: Profil w_escort, Zaehler es_plan/es_screen; W918 Block 2: Profil w_strafe_base; W918: Zaehler pv_gm, bot_pv.gm (Lenkwaffen-Kennzahl); W893: Conquest-Rollen cq_role/cq_tgt/cq_goal/cq_t, Zaehler cq_role; W891: DIAG dbg_av (avoid-Sperrgruende); W815: Profil w_wsel, Zustand ws_hold_t0/ws_hold_tgt/ws_hold_last/ws_rel_t, Zaehler ws_*; W814: Zaehler ap_... (Anfahrt Phase U/K, Erstkontakt 1. Leben, Zugpruefung, Bogen), Zustand ap_run/ap_t1/gs_up_pull; W813: W807, W808, W809, W810 zusammengefuehrt; W808: kein neuer Zustand (Scharfschuetzen-Waffenwahl nur in bot_fire.c slot_value; Profil aim_gate beim Merge weggelassen, LOC_BOT_AI §39); W810: Profil w_range, Zustand chaff_seen, Zaehler rg_*; W809: Profil w_hold, Zaehler pq_sc/pq_hm/pq_hd/pq_lat/pq_at, Zustand der letzten Stellungswahl ep_* (Haltezeit ep_g0); W807: Zaehler pq_*, Messzustand pq_x/pq_z/pq_gx/pq_gz/pq_t; W806: Zaehler cb_..., rs_... (Tempo im Gefecht, Wende nach dem Loslaufen), Zustand rs_run/rs_st/rs_t1; W805: Nahkampf mel_phase/tgt/t0/cool/slot/turn/side, Zaehler mel_*; W804: Lage - Zaehler tw_.., cf_ticks, ret_.., die_.., sit_.., Zustand sit_int/sit_ret_t0/sit_eng2/sit_m, Profil w_sit (Staerkeregler); W738: Profil chaff_reaction_s/chaff_prob (Kopie im Zustand); W801: Zaehler sl_brl/sl_los/sl_rk; W737+W800 zusammengefuehrt; W800: Zaehler ar_pick (Zielwahl mit Flaechenbonus); W737: Formationsreihe ord_row, Sollpunkt-Kandidat ord_pt, Zaehler ord_jam/ord_close, bot_comm_ev.n; W735: Wahrnehmung anfliegender Geschosse (pv[], Zaehler pv_*), Treffer-Aufmerksamkeit (aw_*), Profil evade_view/aware_*; W734: Ausparken (park_wsum, pk_*), Schaltfolge (gs_*), DIAG dbg_nw/dbg_park; W732: Marsch-Kennzahlen (mar_*, mar_path); W733: Zaehler gm_*; W731: Befehle (ord_*, COMM); W727: Neustart-Gedaechtnis (life_*, rsp_*), Chaff-Zaehler je Ursache; W723: Stellung (weave_flank, Zaehler pos_.., ret_.., weave_flank), Profil w_pos; W691: Teamtaktik (team_focus/team_role/leash/cohes_ticks), Profil w_team/dodge_margin/jitter, skip_id; W702: W698 + W699 zusammengefuehrt; W699: Rumpf-Gier des letzten Ticks (hull_prev) statt aim_i; W698: Ebenen/Bereichsgraph (path_rg, path_lay, lay, fine_tl); W696: besuchte Basen (base_seen); W696: Erstkontakt, Pendeln, Drehen im Stand (Zaehler); W668: Geschossliste, Zaehler threats/dodges_proj; Drehen im Stand (turn_since); W685: Feuerlage fstate;
                               * W690: Ausweich-Zaehler (blind/Seite/blockiert), Kontakt, Festgefahren-Zeit, Referenz-Profil */

/* Zufallszwecke (bot_rand zweck) */
enum { BR_AIM_X = 1, BR_AIM_Y, BR_EVADE_DECIDE, BR_EVADE_TIME, BR_EVADE_SIDE, BR_ZIG, BR_PICK, BR_FLANK_SIDE,
       BR_START, BR_REACT, BR_BURST, BR_SNIPE, BR_TACTIC, BR_LOADOUT, BR_THREAT, BR_HOLD, BR_RESPAWN /* W727 */, BR_SLOPE /* W801 */, BR_CHAFF /* W738 */, BR_MELEE /* W805 */ /* BR_STRAFE (W918, letzter Wert) in W938 mit strafe_drive entfernt */ };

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
#define BOT_RANGE_STEPS 24         /* W810: Stuetzstellen der Wunschentfernung zwischen kleinster Mindest- und groesster Hoechstreichweite */
#define BOT_RANGE_BANDS 8          /* W810: Platz fuer Baender der Stellungswahl (bisher hoechstens 5, + Wunschentfernung) */
#define BOT_RANGE_CHAFF 0.85       /* W810: Anteil Lenkwaffen, die ein Gegner mit beobachtetem Chaff taeuscht (W738 §30.8: Veteran 82 %, Ass/Godlike 91 %;
                                    * Spiel W810: Lenkraketen 0 von 13 Treffern gegen Bots) */
#define BOT_RANGE_TOL 0.25         /* W810: Wunschentfernung = groesste Entfernung mit (1 - TOL) des besten Austauschs ("nicht naeher als noetig") */
#define BOT_RANGE_SAFE 0.3         /* W810: ausserhalb der Reichweite seiner beobachteten Waffe genuegt die Haelfte des besten Austauschs (Abstand halten) */
#define BOT_RANGE_AIM 0.004        /* W810: Zielfehler unter Lock (wie bot_fire.c) - die meisten Schuesse im Kontakt fallen unter Lock (W806: 80 %) */
#define BOT_ENGAGE_FEAR0 0.6        /* W696: Gewicht des erlittenen Schadens in der Stellungswahl bei vollen LP (+ Angst bei Verlust) */
#define BOT_LOCK_WAIT 20          /* W717: Ticks Kontakt ohne Lock, bis ungelenkte Waffen frei schiessen und gelenkte in der Waffenwahl
                                   * zurueckfallen (Spiel: Kandidat gilt 40 Ticks, Druck sperrt 18 Ticks - ein erreichbarer Lock steht nach ~0,5 s) */
#define BOT_DODGE_MIN_DMG 150.0    /* W690: Seitenschritt erst ab diesem Schaden je Treffer (Kanone/Rakete/Granate; MG-Kugel 10-60) */
/* W735 Wahrnehmung beim Ausweichen (LOC_BOT_AI §28): Hauptmonitor 60 Grad waagerecht ohne Zoom (py 1,732, W442/EINGABE) um die Sicht, die dem
 * Waffenarm folgt; Raketenalarm VT+0x9C Bit 30 nur fuer Lenkwaffen naeher als 100000 cm (FUN_000CDD90, [0x1ED254]) */
#define BOT_VIEW_MONITOR 0.5236    /* Halbwinkel (rad) */
/* W735 Wahrnehmung je Stufe (Profil evade_view, Halbwinkel rad; Nutzer 8.12.: Rekrut 90, Veteran 180, Ass ~200 Grad ganzer Winkel, Godlike rundum) -
 * mehr als der Hauptmonitor: Seitenblick, Sub-Monitor, Gefuehl fuer die Lage (Stufenmerkmal) */
#define BOT_VIEW_RECRUIT 0.7854    /* 45 Grad */
#define BOT_VIEW_VETERAN 1.5708    /* 90 Grad */
#define BOT_VIEW_ACE 1.7453        /* 100 Grad */
#define BOT_MISSILE_ALARM_M 1000.0
#define BOT_REF_CROSS 10.0         /* Quergeschwindigkeit Referenzziel fuer r_eff (m/s) */
#define BOT_JINK_ACC 2.5
#define BOT_NAV_EXACT_R 60.0       /* W890: genaue Anfahrt (nav_exact) - so viele m vor dem Ziel direkt */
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

/* W804 Lage (bot_threat.c, LOC_BOT_AI §35): Bedrohungsbild je Taktik-Takt (Stapel, aus Weltbild + Karte) - nur, was die Stufe wahrnimmt */
#define BOT_SIT_TTK_MAX 60.0       /* Zeit bis zum Abschuss (s) hoechstens: weiter weg/unerreichbar zaehlt wie eine Minute */
typedef struct bot_thr {
    int valid;                   /* Profil w_sit > 0, Gefechtsmodell >= 1, Weltbild mit VTs */
    double w;                    /* Gewicht (Profil w_sit) */
    uint16_t perc;               /* Gegner im Bild (bekannt: eigene Sicht, Team-Sicht/Radar, Lock-Warnung, Treffer) */
    uint16_t vis;                /* davon im Blick (eigene Sichtlinie im Kegel der Stufe bzw. rundum nach Treffern): Arm und Muendung erkennbar */
    uint16_t on_me;              /* davon zielt auf mich (Arm) bzw. lockt mich (Warnton, nur im Blick zugeordnet) */
    uint16_t lock;               /* davon lockt mich (Warnton der Stufe, einem Gegner im Blick zugeordnet) - Bedroher-Vorzug der Zielwahl */
    double dps[BOT_MAX_VT];      /* erwarteter Schaden je s auf mich, gewichtet nach dem, was ich von seiner Ausrichtung weiss */
    double wgt[BOT_MAX_VT];      /* W807: Anteil seines Feuers auf mir (zielt/lockt 1/1,2, im Blick Arm woanders 0,1-0,3, nur Position 0,5/(1+n)) - Stellungswahl */
    double ttk[BOT_MAX_VT];      /* meine Zeit bis zu seinem Abschuss (s): Anfahrt auf Wirkreichweite + sichtbare LP / mein Schaden (+ Verbuendete am Ziel) */
    double val[BOT_MAX_VT];      /* Wert als Ziel: (Bedrohung auf mich + auf Verbuendete + Grundwert) / Zeit bis Abschuss */
    double in;                   /* Summe dps */
    double m;                    /* Kampfbilanz: erwarteter Schaden, bis alle Gegner im Bild besiegt sind, / eigene LP (> 1: verloren) */
    int cross;                   /* Kreuzfeuer im Bild (zwei Gegner auf mir >= BOT_SIT_CROSS auseinander) */
    int n_thr;                   /* Gegner im Bild, die mich bedrohen (Anteil >= BOT_SIT_W_REACH): ab 2 Uebermacht (Lage-Rueckzug) */
    double ax, az;               /* Richtung weg von der Bedrohung (Einheitsvektor, nach dps gewichtet; 0/0 = keine) */
} bot_thr;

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
    int mv_kind;                 /* W806 Kennzahl: Bewegungsart aus der Taktik (BOT_MV_WEAVE/ORBIT/REV, sonst BOT_MV_MOVE) */
    double nav_v;                /* W806: Fahrwunsch, mit dem bot_nav_steer gerufen wurde (vor Kurven-/Ankunftsgrenzen) */
    double nav_d;                /* W814: Abstand zum Lenkpunkt (Wegpunkt bzw. Ziel) ohne Feinplaner, 0 = unbekannt (Bogen auf der Anfahrt) */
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
    int nav_why;                 /* W732 Kennzahl: Grund der Navigation fuer gedrosseltes Tempo (BOT_NW_*) */
    int gear_why;                /* W732 Kennzahl: Grund fuer einen Gang unter dem 5. (BOT_GW_*), -1 = 5. Gang/kein Vorwaerts */
    int gear_out;                /* W732 Kennzahl: gesetzter Gang (-1 R, 0 Stand, 1..5) */
    int nav_exact;               /* W890: bot_nav_steer faehrt das Ziel genau an (ohne Ankunft am Hindernisrand, letzte BOT_NAV_EXACT_R m direkt) */
    bot_team team;               /* W691: Lagebild dieses Taktik-Takts (nur in bot_tactic_update gefuellt) */
    bot_thr thr;                 /* W804: Bedrohungsbild dieses Taktik-Takts (nur in bot_tactic_update gefuellt) */
} bot_ctx;

/* bot_caps.c */
void bot_caps_compute(bot_map *m);
double bot_t_flight(const bot_weapon_caps *wc, double d);
int bot_guided_ticks(const bot_weapon_caps *wc, double X); /* W733 */
double bot_p_hit(const bot_weapon_caps *wc, double d, double v_cross, double lead, double aim_err, double v_self,
                 double hit_r);
/* W800: Trefferchance mit Flaechenwirkung nach Stufe (u = bot_area_use: 0 = alte Annahme, 1 = Wirkradius des Spiels); *dmg_frac (optional) =
 * erwarteter Schaden je Projektil / voller Schaden (direkt voll, nur in der Flaeche area_share) */
double bot_p_hit_u(const bot_weapon_caps *wc, double d, double v_cross, double lead, double aim_err, double v_self, double hit_r, double u,
                   double *dmg_frac);
double bot_area_use(const bot_profile *p);
int bot_ballistic_pitch(double v, double g, double d, double h, int high, double *pitch);
int bot_aim_ray_pitch(double v, double g, double L, double e, double d, double h, double lim, double *th); /* W730 */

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
double bot_flank_w(const bot_ctx *c); /* W804: Flanken-Gewicht der Stellungswahl (Profil x Archetyp) */
double bot_dmg_rate(const bot_map *m, const bot_vt_caps *att, const bot_wslot *slots, int n_slots,
                    const bot_vt_caps *tgt, double d, double v_cross, double lead, int seen);
/* W800: dto. mit Flaechenwirkung nach Stufe u (bot_area_use) - eigener Schaden; bot_dmg_rate = u 0 (alte Annahme, Gegner-Bedrohung) */
double bot_dmg_rate_u(const bot_map *m, const bot_vt_caps *att, const bot_wslot *slots, int n_slots,
                      const bot_vt_caps *tgt, double d, double v_cross, double lead, int seen, double u);

/* bot_team.c (W691) */
int bot_team_role(const bot_map *m, int vt_type, const bot_wslot *slots); /* slots = eigene Waffen, 0 = nur Typ (Verbuendete) */
void bot_team_update(bot_ctx *c);
double bot_team_cross(const bot_ctx *c, int e, bot_vec3 cand);
double bot_team_sep(const bot_ctx *c, int e, bot_vec3 cand);
double bot_team_leash(bot_ctx *c, double ox, double oz, double ux, double uz);
int bot_team_crossfire(const bot_ctx *c, int e);

/* bot_ctc.c (W890, #264): Capture the Container - Rollen im Team je Taktik-Takt aus dem geteilten Weltbild */
enum { BOT_CTC_NONE = 0, BOT_CTC_RUN, BOT_CTC_FETCH, BOT_CTC_ESCORT, BOT_CTC_DEFEND, BOT_CTC_INTERCEPT, BOT_CTC_N };
int bot_ctc_active(const bot_ctx *c);           /* CTC mit Rollen (Modus, beide Container mit Seite, Profil BOT_F_CTC, Seite bekannt) */
void bot_ctc_plan(bot_ctx *c);                  /* Rolle und Ziel dieses Takts -> s->ctc_role, s->ctc_goal (BOT_CTC_NONE ohne CTC) */
int bot_ctc_decide(bot_ctx *c, int combat);     /* Modusziel vor dem Kampf (combat 1: Ziel im Gefecht) bzw. ohne Ziel: Absicht/Ziel gesetzt -> 1 */
double bot_ctc_target_f(const bot_ctx *c, int i); /* Zielwahl-Faktor fuer Gegner i (< 1 bevorzugt: Traeger meines Containers), 1 = neutral */
double bot_ctc_arrive(const bot_ctx *c);        /* Ankunftsradius der Bewegung fuer die Absicht BOT_INT_CONTAINER (m) */
/* bot_cq.c (W893 BOT-CQ-BASES): Conquest - Rollen im Team je Taktik-Takt aus dem geteilten Weltbild (Basenstand des Spiels) */
enum { BOT_CQ_NONE = 0, BOT_CQ_TAKE, BOT_CQ_ESCORT, BOT_CQ_DEFEND, BOT_CQ_N };
int bot_cq_active(const bot_ctx *c);            /* Conquest mit Rollen (Modus, Basen mit Wert/Radius, Profil BOT_F_CQ, Seite bekannt) */
void bot_cq_plan(bot_ctx *c);                   /* Rolle, Rollenbasis und Ziel dieses Takts -> s->cq_role, s->cq_tgt, s->cq_goal */
int bot_cq_decide(bot_ctx *c, int combat);      /* Modusziel vor dem Kampf bzw. ohne Ziel: Absicht/Ziel gesetzt -> 1 */
double bot_cq_arrive(const bot_ctx *c);         /* Ankunftsradius fuer BOT_INT_BASE (m) */
int bot_cq_holding(const bot_ctx *c);           /* Einnehmer/Verteidiger steht gut im Radius seiner Rollenbasis */
/* bot_manip.c (W890 BOT-CTC-GRAB): Container mit dem Manipulator greifen (Knopf 23, Hauptwaffe), wie ein Spieler */
void bot_manip_update(bot_ctx *c);              /* Holer am Container: Fahrt (Greifabstand), Rumpf und Zielarm auf den Container */
void bot_manip_cmd(bot_ctx *c, bot_cmd *out);   /* Betrieb umschalten, Griff ausloesen; Hauptwaffe im Betrieb sonst gesperrt (Traeger legt nicht ab) */

/* bot_threat.c (W804 Lage, LOC_BOT_AI §35) */
double bot_enemy_dmg_u(const bot_ctx *c, int e, double d, double v_cross, double u); /* Gegner e auf mich: beobachtete Waffe, sonst Vorannahme */
void bot_sit_count(bot_ctx *c);  /* Messung gegen die Wahrheit (nur Zaehler), je Taktik-Takt */
/* bot_position.c (W807 Stellung, LOC_BOT_AI §38) */
void bot_pos_count(bot_ctx *c);  /* Messung Stellung im Gefecht (nur Zaehler), je Taktik-Takt nach der Entscheidung */
double bot_pos_ground(const bot_ctx *c, bot_vec3 p); /* Bodenhoehe (Hoehenraster, sonst p.y) */
double bot_pos_flank_mul(const bot_ctx *c, int e, int pair); /* Faktor auf das Flanken-Gewicht der Stellungswahl (1 = unveraendert) */
int bot_pos_keep_ok(const bot_ctx *c, bot_vec3 tc, bot_vec3 hp, const double *bands, int nb, double rready, int had); /* W809: 1 = bisheriges Stellungsziel als Kandidat */
double bot_pos_keep_bonus(const bot_ctx *c, double sc, double best_grid); /* W809: Haltevorteil (additiv, Wechselschwelle) */
double bot_pos_hyst(const bot_ctx *c, int was); /* W809: Faktor auf die Schwelle eines Umschalters, der im letzten Takt an war */
double bot_pos_los2_w(const bot_ctx *c, int pair); /* Gewicht Sichtlinie zum zweiten Bedroher (0 = aus) */
double bot_pos_grid0(const bot_ctx *c, double phi_me); /* Drehung des Stellungsrasters relativ zur Ziel-Rumpfgier (0 = wie bisher) */
double bot_pos_other(const bot_ctx *c, int k, bot_vec3 cg, double w2, int *hid); /* Faktor eines weiteren Gegners fuer die Stellung cg */
void bot_sit_death(bot_ctx *c);  /* Messung: eigener Tod (aus bot_respawn_track) */
void bot_threat_update(bot_ctx *c); /* Bedrohungsbild c->thr (nach bot_team_update, vor der Zielwahl) */
double bot_threat_pick(const bot_ctx *c, int i, double vmax); /* Faktor auf die Zielbewertung (>= 1, 1 = bester Wert), vmax = groesster Wert im Bild */
int bot_threat_retreat(bot_ctx *c, int lp_retreat, int under_fire); /* 1 = Rueckzug (Kampf verloren), -1 = LP-Rueckzug halten (Kampf gewonnen), 0 = nichts */
int bot_threat_seen_by(const bot_ctx *c, bot_vec3 q, int skip); /* Gegner im Bild mit Bedrohung, die den Punkt q sehen (Rueckzugsweg) */

/* bot_fire.c */
void bot_fire_select(bot_ctx *c);
void bot_fire_decide(bot_ctx *c);
double bot_area_group(const bot_ctx *c, const bot_weapon_caps *wc, double u); /* W805: Flaeche auf weitere Gegner um das Ziel (Faktor) */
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

/* bot_range.c (W810, LOC_BOT_AI §41): Kampfentfernung nach Waffe */
double bot_range_use(const bot_profile *p);                  /* Dosierung je Stufe 0..1 (0 = wie vorher) */
double bot_range_rate(const bot_ctx *c, const bot_wslot *rs, double d, double v_cross); /* eigene Wirkung je s aufs Ziel (Lock-Zielfehler, Chaff) */
double bot_range_want(bot_ctx *c, const bot_wslot *rs, double aggr, double fear, double my_hp); /* Wunschentfernung (m), 0 = keine */
int bot_range_bands(bot_ctx *c, double want, double w, double rmin, double *bands, int nb); /* Band der Wunschentfernung ergaenzen */
double bot_range_out(const bot_ctx *c, const bot_wslot *rs, double d, double v_cross, double out, double w); /* Wirkung einer Stellung, Anteil w */
/* bot_wsel.c (W815, LOC_BOT_AI §43): Waffenwahl nach gemessener Trefferchance je Entfernung */
#define BOT_WS_LOW 0.06          /* W815: Trefferchance je Schuss, unter der ein Schuss "ohne Chance" ist (Messung W810/W815: Kanone frei ab 450 m 1-5 %) */
#define BOT_WS_CHAFF 0.55        /* W815: Lenkwaffe ohne Messzeile gegen Chaff - Abschlag auf die Chance ohne Chaff (Messung W815: getaeuscht 74-90 % der Raketen,
                                  * die dennoch ~18 % treffen; alle Raketen gegen Bots ~45 % der nicht getaeuschten) */
#define BOT_WS_HOLD_MAX 100      /* W815: hoechstens so lange (Ticks) Feuer ohne Chance halten, dann BOT_WS_HOLD_REL Ticks frei (nie Dauer-Halten) */
#define BOT_WS_HOLD_REL 60
#define BOT_WS_AHEAD 8.0         /* W815: bessere Gelegenheit absehbar = Ziel binnen so vieler s naeher, dort >= Schwelle und doppelte Chance */
double bot_wsel_use(const bot_profile *p);                    /* Dosierung je Stufe 0..1 (0 = wie vorher) */
double bot_wsel_ptab(const bot_weapon_caps *wc, double d, int locked, int chaff); /* gemessene Trefferchance je Schuss (Waffe, Entfernung, Lock;
                                 * Lenkwaffe chaff 1 = gegen Chaff-Werfer), < 0 = keine Messung */
double bot_wsel_frac(const bot_ctx *c, const bot_weapon_caps *wc, double d, double p, double frac); /* Schadensanteil der Waffenwahl nach Tabelle (Modell p, frac; u = 0: frac) */
int bot_wsel_hold(bot_ctx *c, int k, const bot_weapon_caps *wc, int locked); /* 1 = Schuss ohne Chance halten (bessere Gelegenheit absehbar) */
void bot_wsel_shot(bot_ctx *c, int k);                        /* Zaehler: Schuss aus Slot k (Abgang im Bestand) */
void bot_wsel_tick(bot_ctx *c);                               /* Zaehler je Tick (nach bot_fire_decide) */

/* bot_melee.c (W805, LOC_BOT_AI §36): Nahkampfmodell */
enum { BOT_MEL_IDLE = 0, BOT_MEL_GO = 1, BOT_MEL_HIT = 2 };   /* Phase: keine / Anfahrt bzw. Schlagbereitschaft am Ziel / Schlag ausgeloest */
enum { BOT_MEL_AB_TURN = 0, BOT_MEL_AB_LOST, BOT_MEL_AB_SWITCH, BOT_MEL_AB_TIME, BOT_MEL_AB_INTENT, BOT_MEL_AB_FAR, BOT_MEL_AB_EXPOSED, BOT_MEL_AB_N }; /* Abbruchgruende */
double bot_melee_use(const bot_profile *p);                   /* Dosierung je Stufe 0..1 (0 = kein Nahkampfmodell) */
double bot_melee_reach(const bot_weapon_caps *wc, const bot_vt_caps *tc); /* Mittelpunktabstand, bis zu dem der Schlag sicher trifft (m) */
void bot_melee_update(bot_ctx *c);                            /* nach bot_tactic_move: Anfahrt/Abstand (Fahrbefehl), Waffenwahl */
int bot_melee_want(bot_ctx *c, int k);                        /* Feuerfreigabe fuer den Nahkampf-Slot k (aus want_fire) */

/* bot_pilot.c */
int bot_pilot_startup(bot_ctx *c, bot_cmd *out);
void bot_pilot_switches(const bot_ctx *c, bot_cmd *out);
void bot_pilot_drive(bot_ctx *c, bot_cmd *out);
double bot_bal_lever(const bot_vehicle_model *vm, double v); /* W702: erlaubter Drehhebel-Anteil L(v) (Gleichgewicht) */
double bot_arc_look(const bot_ctx *c); /* W814: Blickweite (m) nach freiem Raum fuer den Bogen (150 = wie bisher) */
int bot_pull_level(const bot_ctx *c); /* W814: kleinster auf Zug gepruefter Gang auf der Anfahrt (0 = keine Pruefung) */
double bot_direct_rmax(const bot_ctx *c); /* W685: groesste Reichweite der Direktwaffen mit Munition (W732 auch fuer bot_nav.c) */
double bot_bal_speed(const bot_vehicle_model *vm, double k);  /* W702: hoechstes v mit v <= k x L(v) (k = Bogentempo bei vollem Hebel) */
void bot_pilot_aim(bot_ctx *c, bot_cmd *out);
void bot_pilot_weapons(bot_ctx *c, bot_cmd *out);
void bot_eject_wreck(bot_ctx *c, bot_cmd *out); /* W691: Ausstieg nach der Zerstoerung (Fenster ~100 Ticks) */
void bot_eject_alive(bot_ctx *c, bot_cmd *out); /* W691: Ausstieg vor der Zerstoerung nur mit Nutzen */
void bot_respawn_track(bot_ctx *c); /* W727: Leben und fruehen Tod an der Ausrueck-Basis erfassen (je KI-Tick, vor dem Ausstieg) */

/* bot_comm.c (W731): Befehle eines Fuehrers im Bot (Taktik vor/nach der Absicht, Bewegung BOT_INT_FOLLOW, Zaehler) */
int bot_comm_leader_ok(const bot_ctx *c);
void bot_comm_target(bot_ctx *c);
void bot_comm_post(bot_ctx *c);
void bot_comm_move(bot_ctx *c);
void bot_comm_count(bot_ctx *c);

/* ---- W921 BOT-WEAPONS (LOC_BOT_AI §53) ---- */
/* Bit 0 frei: EVTAB (Ausweich-Abschlag nur fuer den Modellanteil bei jeder Waffe, W921 Block 1) verworfen und in W938 entfernt (LOC_BOT_AI §53.5, §54) - EVNG
 * ist die engere Fassung, die im Standard an ist; nicht neu vergeben */
#define BOT_W921_GMCH (1u << 1)    /* W921 Block 3: Lenkwaffe in der Waffenwahl gegen jedes Ziel mit der Chaff-Zeile (jeder VT traegt Chaff, Vorrat 10 je Leben; vorher nur nach gesehenem Wurf) (bot_wsel.c) */
#define BOT_W921_EVNG (1u << 2)    /* W921 Block 3: Ausweich-Abschlag der Waffenwahl nur fuer den Modellanteil (die Messtabelle W815 enthaelt das Ausweichen), wenn in derselben Waffengruppe eine Lenkwaffe die Alternative ist (bot_fire.c) */
/* Bit 3/4 frei: QUIET/QMILD (Einzelschuss ohne Vorhalt halten, W921 Block 5/6) verworfen und in W938 entfernt (LOC_BOT_AI §53.14, §54) - nicht neu vergeben */
/* Bit 5/6 frei: RNG (Fernwaffen-Abstand) und HZA (Haubitzen-Anfahrt, W921 Block 7/8) verworfen und in W938 entfernt (LOC_BOT_AI §53.16, §53.18, §54) - nicht neu vergeben */
#define BOT_W921_DEFAULT (BOT_W921_GMCH | BOT_W921_EVNG) /* W921: Bausteine, die im Spiel an sind - GMCH+EVNG seit W918 Block 11 (PO 17.12., Paket mit w_armface: 120 Halbpartien gepaart Schaden 1,086x, Abschuesse 1,157x, LOC_BOT_AI §52.15); EVTAB verworfen (A/B 12+12 nur in einer Richtung >= 1,15x, §53.5; entfernt W938); Staerke nach Stufe (bot_w921_use); das Labor schaltet je Seite um */
double bot_w921_use(const bot_state *s, uint32_t bit); /* W921: Staerke eines Bausteins 0..1 - Rekrut 0, Veteran 0,5, Ass/Godlike 1; 0 wenn nicht an (BOT_W921_DEFAULT, bot_w921_lab) */
