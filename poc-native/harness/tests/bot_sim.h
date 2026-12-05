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
    double hp, hp_max, energy, energy_max;
    bot_wslot slot[BOT_WSLOTS];
    int active_main, active_sub, pre_main, pre_sub, sel_last_main, sel_last_sub, switch_until;
    int cooldown[BOT_WSLOTS], burst_left[BOT_WSLOTS], burst_gap[BOT_WSLOTS], reload_until;
    int chaff, lock, lock_lost, scope;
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
} sim_vt;

typedef struct sim_proj {
    int alive, owner, weapon, target, guided, indirect;
    uint32_t serial;              /* W668: laufende Nummer je Abschuss (Kennung in der Geschossliste) */
    double x, y, z, vx, vy, vz, speed, travelled, rmax;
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
    uint32_t hash;                /* Satz-Hash-Folge */
    int n_bots;
    int n_bases; bot_base base[BOT_MAX_BASES];
    double *think_us; int think_n, think_cap; /* Zeitmessung je bot_think (nur Test) */
    int shot_ally_in_line;        /* Schuesse mit Verbuendetem in der Linie (Szenario 4) */
    double shot_speed_max;        /* hoechste Eigengeschwindigkeit bei einem Schuss (Szenario 14) */
    int shot_watch;               /* Platz, dessen Schuesse beobachtet werden (-1 = keiner) */
    int trace;                    /* BOT_TRACE=<Platz+1>: Kennzahlen je Sekunde (Fehlersuche, keine Saetze) */
    int water_gears;             /* W663: Wasser-Gangwirkung wie im Spiel (S21) */
    int balance;                 /* W702: Kippmodell wie im Spiel - Hebel ueber sim_tip_lever(v) laedt auf: Lampe BLNC ab 10, Kippen ab 25,
                                  * Sturz ab 40 Ticks Last (320 Ticks bewegungsunfaehig) */
    double tip_v0, tip_v1, tip_hi; /* W702: Kippgrenze des Modells (Hebelanteil 1 bis tip_v0, linear auf tip_hi bei tip_v1) */
    int lock_game;               /* W717: Lock-Kandidat wie FUN_000B4C90 - Strahl (Arm-Gier und -Nick) trifft die Zielmitte im Radius
                                  * max(R, 0,004364 * d * R), R = lock_r des Zieltyps; sonst Kegel 0,35 rad nur in der Gier */
    int lock_block;              /* W717: kein Lock moeglich (Sichtlinie nach Spielkollision verdeckt o. ae.) */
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
