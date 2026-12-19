/* bot_sim.h - W661 BOT-AI: kleine Ersatzwelt fuer den Selbsttest (synthetisch, erfundene Werte).
 * VT-Kinematik nach bot_vehicle_model, Gelaende mit Haengen/Wasser/Gebaeudebloecken, einfache Projektile,
 * gelenkte Raketen, Steilfeuer, Lock-On, Seitenschritt, Chaff, Cockpit-Startsequenz. Kein Spielcode. */
#pragma once
#include "bot/bot_api.h"

#define SIM_PROJ 512

enum { SIM_CTL_BOT = 0, SIM_CTL_IDLE, SIM_CTL_LINE, SIM_CTL_TURRET, SIM_CTL_MISSILER, SIM_CTL_CIRCLE };

/* erfundene Waffen (Index) */
enum { SW_CANNON = 0, SW_MG, SW_SNIPER, SW_MISSILE, SW_ARTY, SW_SALVO, SW_ASSAULT, SW_CHAFF, SW_LONG, SW_SUBMG,
       SW_COUNT };
/* erfundene VT-Typen */
enum { ST_SCOUT = 0, ST_LIGHT, ST_MEDIUM, ST_HEAVY, ST_SNIPER, ST_ARTY, ST_COUNT };

typedef struct sim_vt {
    int present, alive, side, type, ctl;
    double x, z, yaw, speed;      /* speed: vorwaerts (m/s) */
    double lat_v;                 /* Querbewegung (Seitenschritt) */
    double arm_rel, arm_pitch;    /* Waffenarm relativ zum Rumpf */
    double brl[2];                /* W801: Rohr-Nick Haupt-/Nebenwaffe (nur mit sim_world.barrel_rate) */
    double hp, hp_max, energy, energy_max;
    bot_wslot slot[BOT_WSLOTS];
    int active_main, active_sub, pre_main, pre_sub, sel_last_main, sel_last_sub, switch_until;
    int cooldown[BOT_WSLOTS], burst_left[BOT_WSLOTS], burst_gap[BOT_WSLOTS], reload_until;
    int chaff, lock, lock_lost, scope;
    int chaff_fly, chaff_t;       /* W733 Spielmodell: Chaff fliegt 10 Ticks, dann Wolke 40 Ticks (FUN_000D3130, VT+0x2FC) */
    int dodge_prep, dodge_left, dodge_dir, dodge_lever;
    int last_attacker, missile_alarm;
    int lay;                      /* W698: Lage (Ebenenkarten, BOT_M_LAYERS) - Boden ofh[lay] der eigenen Zelle */
    int bal_load, fall_until, falls; /* W702: Kippmodell (sim_world.balance): Last, gestuerzt bis Tick, Stuerze */
    double missile_dist;
    int firing; uint16_t fired_weapon;
    bot_cockpit ck;
    int ck_timer, ox_bad;
    bot_cmd cmd, prev;
    /* Skript (kein Bot) */
    int script_target; double script_speed, script_param;
    /* Statistik */
    int shots, hits, kills, deaths, missiles_in, missiles_hit;
    int shots_w[SW_COUNT], hits_w[SW_COUNT]; /* W691: je Waffe (Treffsicherheit unabhaengig von der Waffenwahl) */
    double dmg_dealt, dmg_taken;
    int mel_left, mel_swings, mel_hits; /* W805 Nahkampf (Spielmodell FUN_000B4410/FUN_000D61F0): verbleibende Schlag-Ticks, Schlaege, Treffer-Ticks */
    /* W890 Manipulator (sim_world.ctc_grab, Spielmodell FUN_0008E800/FUN_0008EEE0): Betrieb, Arm (0 ein, 1 faehrt aus, 2 draussen) seit Tick,
     * Greifer (Ticks seit dem Griff, 0 = bereit), Armwinkel (folgt dem Arm-Nick nach unten, 1 Grad je Tick); Griffe gesamt */
    int mp_on, mp_arm, mp_arm_t, mp_grip, mp_grips;
    double mp_ang;
} sim_vt;

typedef struct sim_proj {
    int alive, owner, weapon, target, guided, indirect;
    uint32_t serial;              /* W668: laufende Nummer je Abschuss (Kennung in der Geschossliste) */
    double x, y, z, vx, vy, vz, speed, travelled, rmax;
    /* W733 Spielmodell (vm.aim_rmax + BOT_WD_GUIDE): Lenkrakete nach FUN_000CBAA0, Luftzerleger nach FUN_000D6940 */
    int game, age, decoy;
    double f, yaw, pitch, ddx, ddz, ox, oz, t3;
} sim_proj;

typedef struct sim_world {
    bot_map *map;
    sim_vt vt[BOT_MAX_VT];
    sim_proj proj[SIM_PROJ];
    bot_state bot[BOT_MAX_VT];
    int64_t tick;
    uint32_t seed;
    double time_left;
    int mode;
    int cockpit;                  /* 1 = Startsequenz simulieren */
    uint32_t world_valid_mask;    /* abgeschaltete Weltgruppen (fuer Rueckfalltests) */
    int ground_hits;              /* W733: Geschosse des Spielmodells, die im Boden/Gebaeude endeten */
    uint32_t hash;                /* Satz-Hash-Folge */
    int n_bots;
    int n_bases; bot_base base[BOT_MAX_BASES];
    double *think_us; int think_n, think_cap; /* Zeitmessung je bot_think (nur Test) */
    int shot_ally_in_line;        /* Schuesse mit Verbuendetem in der Linie (Szenario 4) */
    double shot_speed_max;        /* hoechste Eigengeschwindigkeit bei einem Schuss (Szenario 14) */
    int shot_watch;               /* Platz, dessen Schuesse beobachtet werden (-1 = keiner) */
    int measure;                  /* W813: Labor-Messung Stellung der Bots (bot_state.measure, W807/W809-Zaehler) - Standard aus wie im Spiel, S72/S74 an */
    int trace;                    /* BOT_TRACE=<Platz+1>: Kennzahlen je Sekunde (Fehlersuche, keine Saetze) */
    int water_gears;             /* W663: Wasser-Gangwirkung wie im Spiel (S21) */
    int balance;                 /* W702: Kippmodell wie im Spiel - Hebel ueber sim_tip_lever(v) laedt auf: Lampe BLNC ab 10, Kippen ab 25,
                                  * Sturz ab 40 Ticks Last (320 Ticks bewegungsunfaehig) */
    double tip_v0, tip_v1, tip_hi; /* W702: Kippgrenze des Modells (Hebelanteil 1 bis tip_v0, linear auf tip_hi bei tip_v1) */
    int lock_game;               /* W717: Lock-Kandidat wie FUN_000B4C90 - Strahl (Arm-Gier und -Nick) trifft die Zielmitte im Radius
                                  * max(R, 0,004364 * d * R), R = lock_r des Zieltyps; sonst Kegel 0,35 rad nur in der Gier */
    int lock_block;              /* W717: kein Lock moeglich (Sichtlinie nach Spielkollision verdeckt o. ae.) */
    /* W731 Befehle (COMM): squad_on = Befehls-Tick vor den Bots (Saetze des letzten Ticks wie der Satzpuffer im Spiel), humans = befehlende
     * Plaetze; comm_hold/comm_raste = Testeingabe je Platz (Bits 0..3 = COMM1..4 in diesem Tick gedrueckt, Tuner-Raste 0..15) */
    int squad_on;
    uint16_t humans;
    bot_squad squad;
    int comm_hold[BOT_MAX_VT], comm_raste[BOT_MAX_VT];
    int gear_lug;                /* W732: 5. Gang wie im Spiel - unter 0,3 x v_max zieht er nicht (aus dem Stand Kriechen bei 0,25 x v_max, W662 S22);
                                  * W734: 2 = auch der 3./4. Gang zieht erst ab der halben Spitze des kleineren Gangs (darunter Kriechen dort, Anfahrprobe W734:
                                  * VT 5 im 4. Gang aus dem Stand 6-11 m/s ueber 20 s, Spitze des 3. ~21 m/s); W814: 3 = wie 2, aber der 4. Gang zieht erst ab der
                                  * Spitze des 3. und der kriechende 4./5. Gang haelt sein Tempo (gewinnt nichts, verliert kaum - Spur W814: VT 5 68 s im 4. Gang
                                  * bei 11-14 m/s, Gangprobe W732: VT 5 im 5. aus 11,8 m/s nach 10 s 9,7) */
    int gait;                    /* W734: Gang-Rhythmus wie im Spiel - gemeldetes Eigentempo pulsiert im Schrittakt (1,5 s; 1. Gang +-80 %, 2. +-50 %,
                                  * 3. +-20 %, 4./5. +-10 %), ein Gangwechsel nimmt 20 % Tempo (Anfahrprobe W734; S61) */
    double vtop_scale;           /* W734: echte Spitze je Gang = gear_speed x v_max x vtop_scale (0 = 1); < 1: die KI ueberschaetzt v_max (VT 14/23) */
    int area_hits;               /* W800: Treffer in der Flaeche (Mindestschaden, nicht direkt getroffen) */
    double barrel_rate;          /* W801: Rohr-Nachfuehrung wie FUN_0008E2B0 (rad/Tick, Anteil 0,5 je Tick, Waffenwechsel -> Wechselstellung 0),
                                  * Geschosse fliegen mit dem Rohr, nicht mit der Loesung; liefert bot_own.shot_pitch (0 = aus, Rohr = Loesung) */
    /* W890 CTC-Modell wie FUN_00017E00 (sim_ctc_setup, nur mit mode BOT_MODE_CTC): Container je Seite (Lage, Heimat, Traeger, liegt seit Tick), Bestand,
     * Wertungen je Seite und Aufnahmen [Container][0 eigene Seite, 1 Gegner]. Aufnahme beim Beruehren (ctc_touch m, kleinster Platz zuerst), Wertung
     * innerhalb 50 m einer Basis mit Besitzer = Seite des Traegers, solange der eigene Container nicht beim Gegner ist; Traeger tot -> faellt; liegt er
     * 2400 Ticks, kehrt er heim. */
    int ctc_on;
    double ctc_x[2], ctc_z[2], ctc_hx[2], ctc_hz[2], ctc_touch;
    int ctc_car[2], ctc_stock[2], ctc_caps[2], ctc_picks[2][2], ctc_drops[2];
    int64_t ctc_since[2];
    /* W890 BOT-CTC-GRAB: Aufnahme nur mit dem Manipulator (statt Beruehren): Handziel vor dem VT aus dem Armwinkel (grab_h0 - grab_hk x Winkel hoch,
     * grab_f0 + grab_fk x Winkel voraus), Container grab_cy ueber dem Boden; Anzeige "greifbar" und Griff, wenn das Handziel <= 3 m am Container ist */
    int ctc_grab;
    double grab_h0, grab_hk, grab_f0, grab_fk, grab_cy;
    /* W893 Conquest-Einnahme wie FUN_0002BB20 (sim_cq_setup): Fortschritt je Basis und Platz (+1/Tick im Radius, lebend; sonst 0), beide Seiten im
     * Radius -> neutral und alle 0; eine Seite allein -> neutral bis 600, dann Besitzer; Wert aus der Kasse der bisherigen Kassen-Seite (base.holder)
     * in die der Einnehmerseite (Kappung 0..999). Einnahmen je Seite, Tick der ersten Einnahme, Einnahmen je Basis und Seite. */
    int cq_on;
    int cq_prog[BOT_MAX_BASES][BOT_MAX_VT];
    int cq_pts[2], cq_takes[2], cq_btakes[BOT_MAX_BASES][2];
    int64_t cq_first[2];
} sim_world;

/* Karte: Tabellen und flaches Gelaende anlegen (danach Gelaende/Gebaeude anpassen, dann bot_mission_init) */
void sim_map_tables(bot_map *m);
void sim_map_flat(bot_map *m);
void sim_map_hill(bot_map *m, double cx, double cz, double h, double r);
void sim_map_lake(bot_map *m, double cx, double cz, double r, double depth);
void sim_map_building(bot_map *m, double cx, double cz, double hx, double hz, double yaw, double height);

void sim_init(sim_world *w, bot_map *m, uint32_t seed, double time_left);
int sim_add(sim_world *w, int platz, int side, int type, int ctl, const bot_profile *prof, double x, double z,
            double yaw);
void sim_loadout(sim_world *w, int platz, int main0, int main1, int sub0, int sub1);
void sim_step(sim_world *w);
void sim_fill_world(const sim_world *w, int platz, bot_world *bw);
double sim_ground(const sim_world *w, double x, double z);
int sim_los(const sim_world *w, int a, int b);
int sim_lock_cand(const sim_world *w, int p);
void sim_ctc_setup(sim_world *w, double hx0, double hz0, double hx1, double hz1, int stock); /* W890: Heimat je Seite + je eine Basis (Besitzer = Seite) */
void sim_cq_setup(sim_world *w, double zone_r, int pts); /* W893: Einnahmemodell fuer die angelegten Basen (Wert je Basis vorher in base.value, Kassen-Seite = Besitzer) */
