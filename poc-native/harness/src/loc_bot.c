/* loc_bot.c - W662 BOT-SOLO: Anbindung der eigenen Bot-KI (harness/src/bot/) an Line of Contact 1.0.
 *
 * Schalter loc_bots (Standard 0, Experimental): Gegner-/Verbuendeten-Bots im System Link (W711: fuer Spieler nur ueber das
 * Bot-Overlay der Lobby, offline/LAN und ueber steelnet; der Schalter bleibt fuer Labor/Tests). Ansatz A (KONZEPT_LOC_BOTS §2): jeder Rechner rechnet alle Bots selbst,
 * deterministisch, nichts geht uebers Netz; nur Lockstep. Spielstellen: docs/loc/LOC_BOT.md (W660), KI:
 * docs/loc/LOC_BOT_AI.md (W661), Bericht BERICHT_M2 "W662".
 *
 * Ablauf:
 *   Missionsstart (Lobby 0x4C, @0x5C616 Fichen): Plaetze, Seiten (nach dem im Spiel gewaehlten Modus), VT und
 *     Waffensatz (bot_pick_vt_mask/bot_pick_loadout aus den Spieltabellen), Name "[BOT] <Rufname>"; Pilot- und VT-Block
 *     je Bot-Platz aus dem Eintrag des Hosts (Platz 0, auf allen Rechnern gleich) gebaut.
 *   @0x5C61E Maske/Spielerzahl: Bot-Bits, Spielerzahl >= hoechster Bot-Platz + 1.
 *   @0x127667/@0x127781 Conquest-Startpunkte: Bot-Plaetze gelten als belegt.
 *   Erste Entnahme eines Bots: bot_map aus dem Spiel (Hoehenraster, Wasser, Zone, Basen, Waffen-/VT-Tabellen,
 *     bot_vehicle_model aus LOC_BOT.md §5/§10) -> bot_mission_init (synchron, deterministisch).
 *   Je Entnahme (rbi_e920, nur Lockstep): bot_world aus dem Spielstand am Tickanfang (Konvention KONZEPT §3.1, Spiel-
 *     Gier ist schon die des Weltbilds, cm -> m), dann bot_think genau einmal je (Platz, Entnahme-Index); Stau ->
 *     gespeicherter Satz. STANDBY (Basiswahl, Ausruecken) bedient loc_bot.c selbst (Spielablauf, keine KI).
 * Jede Spielstelle per Bytevergleich; Abweichung -> LOCBYTES LOCBOT ... Bots aus, Original laeuft weiter.
 * Logs nur Zahlen (LOCBOT), keine Saetze/Eingaben. Bot-Zustaende: Bloecke ohne Zeiger (Rollback-Vorbereitung). */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "loc_bot.h"
#include "loc_rulenet.h" /* W668: Bot-Liste des Hosts */
#include "loc_botload.h" /* W705: VT-Tabelle und Waffen-Presets */
#include "loc_bot_arm.h" /* W717: Nick-Konvention */
#include "loc_ray.h"     /* W724: Kollisionsstrahl des Spiels */
#include "bot/bot_api.h"
#include "hcfg.h"
#include "hlog.h"

typedef uint32_t u32;

int loc_rb_input_hooked(void); /* loc_rb_input.c: Entnahme-Hook @0x4E920 installiert */

/* ---- LoC 1.0 (Dekompilat w245_decall.txt, LOC_BOT.md) ---- */
#define LB_VA_FICHE 0x5C616u   /* call 0x4FA80 */
#define LB_VA_MASK 0x5C61Eu    /* call 0x50E10 */
#define LB_VA_OCC1 0x127667u   /* call 0x4F5A0 */
#define LB_VA_OCC2 0x127781u   /* call 0x4F5A0 */
#define LB_FN_FICHE 0x4FA80u
#define LB_FN_MASK 0x50E10u
#define LB_FN_OCC 0x4F5A0u     /* Platz belegt (Adresse in PEERS+0, 36 B != 0) */
#define LB_FN_CONN 0x4F7F0u    /* Platz verbunden ([[0x3116AC]+16i] Bit 0) */
#define LB_MODE_PTR 0x72799Cu  /* u8: 2 = System Link */
#define LB_MASK 0x306830u      /* Teilnehmermaske der Mission */
#define LB_NPL 0x3071A0u       /* Spielerzahl (hoechster Platz + 1) */
#define LB_ME 0x3071B0u        /* eigener Platz */
#define LB_TAKEN 0x306804u     /* in diesem Tick schon entnommene Plaetze (FUN_0001D4C0) */
#define LB_SYNC 0x30708Cu      /* int je Platz: Sync-Byte des zuletzt entnommenen Rahmens */
#define LB_TAKENW 0x309474u    /* u16 je Platz: Entnahme-Zaehler */
#define LB_TICK 0x3070F4u      /* Spieltick */
#define LB_RING 0x371888u      /* TCP-Ringe: je Platz 0xE08 B; +0 Lese-, +4 leer; Eintraege ab +8, 0x1C B */
#define LB_PEERS 0x3116B0u     /* *: Spielertabelle, 0x300 B je Platz (+0x4C Pilot 0x2A4 B, Pilot+0x24 Seite) */
#define LB_NET 0x361708u       /* *: Lobby/NET; +0x1F70 VT-Bloecke (0x19C je Platz), +0x5180 Ringfuellstand je Platz */
#define LB_OWNPILOT 0x72702Cu  /* *: eigener Pilot (+0x24 Seite) */
#define LB_ROLES 0x285C20u     /* je VT-Typ 0x18 B: +0 Hauptwaffenliste, +4 Nebenwaffenliste (Ende 0xFF), +0x13 Rolle */
#define LB_ENG 0x5BE440u       /* eng_data je VT-Typ 0xC0 B */
#define LB_WTAB 0x6D8170u      /* Zeiger Waffentabellen Haupt/Neben/Chaff, 0x54 je Waffe */
#define LB_WCNT 0x6D8180u      /* Anzahl Haupt/Neben/Chaff */
#define LB_VT0 0x5C50D0u       /* VT je Platz, 0xAE8 B */
#define LB_VTS 0xAE8u
#define LB_CP0 0x390CA0u       /* Cockpit-Automat je Platz, 0x374 B */
#define LB_CPS 0x374u
#define LB_GMODE 0x306B1Cu     /* 0 Conquest, 1 Battle Royal, 2 Capture the Container */
#define LB_LEFT 0x30700Cu      /* Restzeit (Ticks) */
#define LB_DUR 0x307280u       /* Missionsdauer (Ticks, 72000 = 60 min) */
#define LB_HGT 0x2FCEDCu       /* *: Hoehen je Rasterpunkt f32 cm, Index j*W+i, Punkt (i,j) bei (i,j)*5000 cm */
#define LB_GW 0x307248u        /* Rasterpunkte x */
#define LB_GH 0x307174u        /* Rasterpunkte z */
#define LB_WATER_ON 0x306BF0u  /* != 0: Wasserstand gilt (FUN_0002F5C0) */
#define LB_WATER 0x306C0Cu     /* f32 cm */
#define LB_ZONE 0x306920u      /* int cm Abstand der Spielzone zum Kartenrand (FUN_0001E1D0-Umfeld) */
#define LB_NBASE 0x3067C0u     /* Anzahl Conquest-Basen */
#define LB_SIDEPTS 0x3068D4u   /* W702: Conquest-Punkte je Seite (u32 x 2, LOC_RESPAWN §1.3) */
#define LB_BASE0 0x2F7108u     /* je Basis 0x4C B: +0 Besitzer, +0x48 Objektzeiger (Position +0xC/+0x10/+0x14) */
#define LB_OBJT 0x2F70ACu      /* *: Objekttabelle 0x60 je Objekt */
#define LB_CONT0 0x306F20u     /* Container Seite 0/1: Objekt-Index */
#define LB_STATE 0x10000000u   /* VT+0x98 Bit 28 STANDBY */
#define LB_OUT 0x80000u        /* VT+0x98 Bit 19 raus */
/* W668 Geschossliste (LoC 1.0, Aktualisierung FUN_000CDD90): Kopf; je Eintrag +4 Flags (Bit 0 aktiv), +0x5C Abschusspunkt, +0x28 Ziel-Platz (u16,
 * 0xFFFF keiner), +0x80 Lage im vorigen Spieltick / +0xB0 jetzt (f32 cm), +0x154 Schuetze (VT, +0x92 Platz), +0x16C Flugstrecke
 * (cm), +0x1B4 naechster Eintrag. Ein Spieltick = ein Bot-Tick (50 ms; Lauf P3M2: +0x16C waechst je Tick um |+0xB0 - +0x80|). */
#define LB_PROJ_HEAD 0x6D0CD8u
#define LB_PROJ_MAX 96

/* Knopf-Bits im Satz (LOC_BOT.md §3) fuer den STANDBY-Ablauf */
#define LB_B_FIRE 6

#define LB_MAXB 9
#define LB_CACHE 64
#define LB_COST 1024

typedef struct {
    u32 idx;        /* Entnahme-Index + 1, 0 = leer */
    uint8_t hdr[8]; /* Kopf wie das Original */
    uint8_t in[14]; /* Eingabesatz */
    uint8_t pad[2];
} lb_fr_t;

/* W702 Kennzahl "erhaltene Treffer je Lage" (nur Zahlen): Abschnitte in sx_t/sx_h - Abstand zum naechsten lebenden Gegner
 * (<150/<300/<500/<800/sonst), Absicht (BOT_INT_*), Tempo (<1,5/<6/<12/sonst m/s), Manoever (Seitenschritt/Gefechtsbewegung/keins),
 * gelockt von einem Gegner (nein/ja), eigenes Feuer (nein/ja), Gegner im Umkreis 500 m (0/1/2/3+), Kontakt (nein/ja), VT+0x98 Bit 6
 * (nein/ja), Bit 22 BLNC (nein/ja); nur Treffer: Schuetze = eigenes Ziel (nein/ja) */
#define LB_SX_DIST 0
#define LB_SX_INT 5
#define LB_SX_SPD (LB_SX_INT + BOT_INT_COUNT)
#define LB_SX_MAN (LB_SX_SPD + 4)
#define LB_SX_LOCK (LB_SX_MAN + 3)
#define LB_SX_FIRE (LB_SX_LOCK + 2)
#define LB_SX_NEAR (LB_SX_FIRE + 2)
#define LB_SX_CONT (LB_SX_NEAR + 4)
#define LB_SX_F6 (LB_SX_CONT + 2)
#define LB_SX_BLNC (LB_SX_F6 + 2)
#define LB_SX_ATT (LB_SX_BLNC + 2)
#define LB_SX_N (LB_SX_ATT + 2)
#define LB_SX_DIMS 10

#define LB_BAL_N 24 /* W702: Klassen Tempo (<5/<10/<15/<20/<25/sonst m/s) x Drehhebel-Betrag (<32/<64/<96/sonst) */

/* Kennzahlen je Bot (nur Zahlen; LOC_BOTS_VERHALTEN §7) */
typedef struct {
    u32 hits, kills, deaths, hits_rear, dmg, hits_taken, dmg_taken;
    u32 lockfar;          /* Ticks: Lock, Ziel > 70 % der Reichweite der aktiven Hauptwaffe, kein Feuer */
    u32 eng_n; double eng_sum; /* Distanz zum Ziel beim Schuss */
    u32 stuck_cur, stuck_max, stuck_ev, stuck_ev_log; /* Ticks ohne Fortschritt trotz Gas */
    u32 alive_ticks;
    u32 cls_shots[BOT_WC_COUNT], cls_hits[BOT_WC_COUNT];
    double ammo0, ammo_half, ammo_now; int half_set;
    double ammo_used;   /* W696: verbrauchte Schuss ueber alle Leben (Summe der Bestandsabnahmen; Nachfuellen beim neuen VT zaehlt nicht) */
    double dist;
    /* W663 Gelaende (nur Zaehler): Wasser/Hang je gewaehltem Gang (0 = R, 1..5), Festfahr-Ursachen */
    u32 wat_ticks, wat_entries, wat_gear[6], up_ticks, up_gear[6], dn_ticks, stuck_total, stuck_total2, stuck_cause[4], was_in_water;
    double wat_v, up_v, wat_depth_max, flat_v; u32 flat_ticks;
    u32 aimerr_n[2], aimerr_ok[2], aim_log; double aimerr_sum[2]; u32 shots_lk[2], hits_lk[2], shots_fss[2], hits_fss[2]; double pitch_sum, pitch_abs; /* ohne/mit Lock; Nickfehler ohne Lock */ /* W663: Zielfehler beim Schuss ohne/mit Lock */
    u32 band_shots[4], band_hits[4]; /* W663: Schuesse (Distanz zum Ziel beim Abzug) und Treffer (Distanz beim Treffer) je Band */
    u32 dep_n, dep_sum, dep_max, dep_fail, dep_open, dep_k, dep_deaths; int dep_run; double dep_x, dep_z; /* W663: Ausruecken = Ticks bis 200 m vom Startpunkt je Leben */
    /* W702: erhaltene Treffer je Lage (Nenner = Lebens-Ticks in dieser Lage), Lage des letzten Ticks in sx_cur (LB_SX_*) */
    u32 sx_t[LB_SX_N], sx_h[LB_SX_N]; int sx_cur[LB_SX_DIMS]; u32 sx_weave, sx_contact;
    u32 f98_prev, f6_n, f22_n, f6_log; /* W702: Flankenzaehler VT+0x98 Bit 6 / Bit 22 (BLNC) */
    u32 bal_t[LB_BAL_N], bal_on[LB_BAL_N], bal_f6[LB_BAL_N];
    /* W702 Kontakt (Ziel sichtbar in Waffenreichweite): Ticks, davon Abzug/Lock/FSS, Ticks je Abstand zum Ziel (<200/<400/<700/sonst),
     * Schuss-Ticks und verbrauchte Schuss je Waffenklasse */
    int ct_now; u32 ct_ticks, ct_fire, ct_lock, ct_fss, ct_band[4], ct_shots[BOT_WC_COUNT]; double ct_rounds[BOT_WC_COUNT];
    /* DIAG W717 (loc_bots_diag): Kontakt ohne Lock auf das Ziel - Kandidat des Spiels (VT+0x384) und Abstand des Fadenkreuz-Strahls
     * (VT+0x39C -> VT+0x348) zum Ziel gegen den Radius aus FUN_000B4C90 (max(R, (60 - VT+0x414) / 55 * 4e-5 * Abstand * R), R je VT-Typ) */
    u32 ld_n, ld_cand, ld_none, ld_in, ld_front; double ld_h, ld_v, ld_x, ld_ang, ld_d;
    /* W717 Kennzahl (nur Zaehler): Lock auf das Ziel -> erster Abzug (Ticks), Locks ohne Schuss, Kontakt-Ticks mit Lock ohne Abzug */
    int lf_on, lf_shot; u32 lf_t0, lf_locks, lf_n, lf_sum, lf_lost, lf_nofire;
    int lc_on, lc_shot; u32 lc_t0, lc_n, lc_sum, lc_lost; /* dasselbe ab Lock im Kontakt (Ziel sichtbar in Waffenreichweite) */ /* W702: Ticks, BLNC-/Bit-6-Flanken je Klasse Tempo x Drehhebel (LB_BAL_N) */
} lb_kpi_t;

typedef struct {
    int slot, side, vt, prof, arche, inited;
    int vtsel;            /* W668: VT-Wahl der Liste (LBR_VT_*: zufaellig, Generation 1..3, W705 Einzel-VT) */
    int vtype, preset;    /* W705: Einzel-VT der Liste (vtsel == LBR_VT_SINGLE); preset = angewandtes Preset (-1 = eigene Wahl) */
    u32 seed;
    uint16_t wpn[6];      /* Index in s_map.weapon */
    char name[20];
    u32 n_take, n_gen, n_rep, n_stall, t_run;
    int last_fired_slot;
    float lx, lz; int have_pos; float px40, pz40; u32 k40;
    lb_kpi_t kpi;
    int rsp_wait;         /* W702: Neustart-Basiswahl - Entnahmen bis zur naechsten Eingabe (Wirkung abwarten) */
    u32 rsp_steps, rsp_picks; /* W702: Zeigerschritte, Bestaetigungen (KPI) */
    int rsp_in, rsp_cash_now; /* W691: in STANDBY (letzter Aufruf), in dieser STANDBY-Phase schon wegen leerer Kasse gewartet */
    u32 rsp_n, rsp_out, rsp_cash_ev, rsp_cash_ticks; /* W691 Nutzer 3.12. "keinen Respawn bemerkt": STANDBY-Phasen (nach Verlust/Ausstieg),
                                                    * davon wieder ausgerueckt, Phasen/Ticks mit leerer Kasse (Seitenpunkte <= VT-Preis) */
    double terr_slope;    /* W663: Hang laengs der Fahrt im letzten Tick (KPI) */
    int last_shot_lock;   /* W663: letzter Schuss mit Lock auf das Ziel (KPI) */
    int last_shot_fss;    /* W685: letzter Schuss mit FSS an (KPI) */
    int gp_gear; u32 gp_since; double gp_v[5][11]; u32 gp_n[5][11]; /* DIAG Gangprobe: Tempo je Gang und Gelaendeklasse */
    double dp_x, dp_z, dp_yaw, dp_e0, dp_emin; u32 dp_move; /* DIAG W690 Dodgeprobe: Lage/Energie zu Versuchsbeginn */
    u32 human_ticks;      /* DIAG W717: Testfolge Mensch - Ticks im Stand vor dem Gegner */
    bot_state st;
    lb_fr_t cache[LB_CACHE];
} lb_bot_t;

/* Spielstand-Spur je Platz (einmal je Spieltick; Geschwindigkeit, Treffer, Schuesse anderer VTs) */
typedef struct {
    int have; u32 tick;
    double x, y, z, vx, vz;
    int hp, alive;
    int mag[6];
    int fired; uint16_t fired_w;
    u32 drop_tick; int drop_att; /* letzter LP-Verlust (Tick, Angreifer): zusammenhaengende Verluste = ein Treffer */
} lb_trk_t;

typedef struct { /* W668: Geschoss im Flug (einmal je Spieltick aus der Liste) */
    u32 id;
    double x, y, z, vx, vy, vz, age;
    int owner, target;
    uint16_t weapon; /* W690: Index in bot_map.weapon (Art 0 Haupt-, 1 Nebenwaffe + Waffen-ID +0xE), BOT_NONE = unbekannt */
    int guided;      /* W727: Flugbahntyp +0x10 (Kopie von Waffe+0x50 beim Abschuss) 3 oder 8 = Lenkwaffe */
} lb_pj_t;

static struct {
    int active, n, mode, map_ok, me, player_side, pl_on, ended;
    u32 seed;
    lb_bot_t b[LB_MAXB];
    lb_bot_t pb;          /* DIAG loc_bots_player: eigener Platz */
    lb_trk_t trk[10];
    u32 trk_tick; int trk_have;
    lb_pj_t pj[LB_PROJ_MAX]; int npj; /* W668 */
    u32 player_hits, player_deaths, player_dmg;
    u32 n_main, n_sub, n_chaff;
} s_lb;

static int s_inst, s_prep;
static bot_map s_map;
static u32 s_wstat[64][6][3]; /* DIAG W663 loc_bots_waterstat: je VT-Typ, Tiefenband, (faehrt > 3 m/s, steht < 0,5, dazwischen) */        /* ~1,6 MB, einmal je Mission */
static double lb_ground(double x, double z);
static double lb_slope_here(double x, double z);
static bot_world s_world;
static u32 s_cost[LB_COST], s_cost_n; /* DIAG: Kosten je bot_think (ns), nicht im Bot-Zustand */
static LARGE_INTEGER s_qpf;
static volatile LONG s_hud_n, s_hud_p95, s_hud_stuck;

static const char *const k_callsigns[] = { /* erfundene Rufnamen, keine Personen */
    "Anvil", "Bramble", "Cinder", "Drift", "Ember", "Flint", "Gale", "Hollow", "Ivory", "Jolt", "Kestrel", "Lumen",
    "Mortar", "Nettle", "Onyx", "Pike", "Quill", "Rook", "Sable", "Thorn", "Umber", "Vane", "Wren", "Yarrow"};

static u32 rd32(u32 va)
{
    u32 v = 0;
    __try { v = *(volatile const u32 *)(uintptr_t)va; } __except (EXCEPTION_EXECUTE_HANDLER) { v = 0; }
    return v;
}
static unsigned rd16(u32 va)
{
    unsigned v = 0;
    __try { v = *(volatile const uint16_t *)(uintptr_t)va; } __except (EXCEPTION_EXECUTE_HANDLER) { v = 0xFFFFu; }
    return v;
}
static unsigned rd8(u32 va)
{
    unsigned v = 0;
    __try { v = *(volatile const uint8_t *)(uintptr_t)va; } __except (EXCEPTION_EXECUTE_HANDLER) { v = 0xFFu; }
    return v;
}
static float rdf(u32 va)
{
    float v = 0.f;
    __try { v = *(volatile const float *)(uintptr_t)va; } __except (EXCEPTION_EXECUTE_HANDLER) { v = 0.f; }
    return v;
}
static u32 lb_vt(int slot) { return LB_VT0 + (u32)slot * LB_VTS; }
static u32 lb_cp(int slot) { return LB_CP0 + (u32)slot * LB_CPS; }

/* W668: 1 = die naechste Mission hat Bots (Liste des Matches nicht leer, System Link, Bots installiert) -> Lockstep */
int loc_bot_cfg(void)
{
    lbr_roster r;
    if (!s_inst || rd8(LB_MODE_PTR) != 2u) return 0;
    loc_rule_bots_get(&r, NULL, NULL);
    return r.n > 0;
}

int loc_bot_syslink(void)
{
    return s_inst && rd8(LB_MODE_PTR) == 2u;
}

int loc_bot_slot_is(uint32_t i)
{
    int k;
    if (!s_lb.active || i > 9u || !(rd32(LB_MASK) >> i & 1u)) return 0;
    for (k = 0; k < s_lb.n; k++)
        if (s_lb.b[k].slot == (int)i) return 1;
    return 0;
}

static lb_bot_t *lb_find(int slot)
{
    int k;
    for (k = 0; k < s_lb.n; k++)
        if (s_lb.b[k].slot == slot) return &s_lb.b[k];
    if (s_lb.pl_on && s_lb.pb.slot == slot) return &s_lb.pb;
    return NULL;
}

/* ================= Tabellen aus dem Spiel -> bot_map (Waffen, VTs, Fahrmodell) ================= */

/* Fahrmodell LoC 1.0 (LOC_BOT.md §5.2/§10, Messlaeufe P1-P3; nur Zahlen) */
static void lb_vmodel(bot_vehicle_model *vm)
{
    bot_vehicle_model_defaults(vm);
    vm->pedal_max = 255;
    vm->pedal_dead = 12;
    /* Endgeschwindigkeit je Gang als Anteil des 5. Gangs (P1-P3: 1. ~0,14, 2. ~0,27, 3. ~0,45, 4. ~0,6, R ~ 2. Gang) */
    vm->gear_speed[0] = -0.27;
    vm->gear_speed[1] = 0.0;
    vm->gear_speed[2] = 0.14;
    vm->gear_speed[3] = 0.27;
    vm->gear_speed[4] = 0.45;
    vm->gear_speed[5] = 0.60;
    vm->gear_speed[6] = 1.00;
    vm->lever_max = 127;
    vm->lever_dead = 20.5;            /* |Hebel| <= 20 dreht nicht */
    vm->turn_full = 1.0;              /* Drehrate je VT unten schon gemessen skaliert */
    vm->turn_sign = -1.0;             /* Drehhebel > 0: Gier nimmt ab */
    vm->aim_x_per_unit = -0.0163625;  /* Zielhebel x > 0: Arm-Gier negativ (Lage, nicht Rate) */
    /* W717: Bot-Nick = Hoehenwinkel (oben positiv). Spiel: Hebel y > 0 -> VT+0x278 positiv, aber VT+0x278 positiv = Arm nach UNTEN - der
     * Zielstrahl VT+0x348 = VT+0x39C + Rot(VT+0x278, Gier) * 2500 m hat y = -sin(VT+0x278) (FUN_000B8B00, Lauf W717_h4 "Lockroh"). Bis W717
     * zielte die KI vertikal gespiegelt: Lock-Kandidat (FUN_000B4C90) nie, Freifeuer daneben (W663 I7M2 ohne Lock 1/186 Treffer). */
    vm->aim_y_per_unit = LOC_BOT_AIM_Y_PER_UNIT;
    vm->arm_pitch_rate = 0.0524;
    vm->dodge_prep_ticks = 2;
    vm->dodge_ticks = 20;             /* W690 Probe P2: ab ~20 Ticks Pedal voller Schritt ~50 m, Energie 9,5 */
    vm->dodge_speed = 22.0;
    { /* W690 Probe P2 (loc_bots_dodgeprobe, 9 VTs, 4 Typen, im Stand): Querweg nach h Ticks Pedal - Loslassen bricht ab, die
       * Bewegung laeuft etwa so lange nach, wie gehalten wurde (Ende ~2h Ticks, voller Schritt nach ~27). Mittel 3:1,6 4:3,8 6:9,9
       * 8:20 10:25 13:37 16:41 20:51 m; Tabelle vorsichtig (leichte VTs ~15 % kuerzer). Energie 0,5 je Tick ab dem 2. */
        static const double k_lat[BOT_DODGE_HMAX + 1] = { 0.0, 0.0, 0.0, 1.0, 2.5, 5.0, 7.5, 12.0, 16.0, 19.0, 22.0, 26.0, 30.0,
                                                          34.0, 36.0, 37.5, 38.5, 41.0, 44.0, 46.0, 48.0, 48.0, 48.0, 48.0, 48.0 };
        memcpy(vm->dodge_lat, k_lat, sizeof k_lat);
        vm->dodge_coast = 2.0;
        vm->dodge_end_max = 28;
    }
    vm->dodge_reserve_min = 0.40;
    vm->weapon_switch_ticks = 30;
    vm->reload_ticks = 60;
    vm->lock_range = 1500.0;
    vm->lock_cone = 0.35;
    vm->lock_lead = 0.0;
    vm->weapon_height = 14.0;
    vm->target_height = 9.0;
    vm->view_range = 2500.0;
    vm->hatch_ticks = 3;
    vm->water_gear_max = 3; /* W663 Gangprobe G2: im Wasser 4./5. Gang 0 m/s */
    vm->steep_slope = 0.35;
    vm->steep_gear_max = 2;
    vm->deep_depth = 6.0;   /* W663 Lauf I8M2: leichte VTs (Typ 5/14) standen in ~9 m Wasser im 3. Gang */
    vm->deep_gear_max = 2;
    vm->lock_fire = 1; /* W663 Lauf I7M2: ohne Lock 1/186 Treffer, mit Lock 47/143 */
    /* W702 Gleichgewicht (Lauf R4, Mission 0, 10 VTs, Volllauf): BLNC-Flanken je 1000 Ticks - unter 15 m/s ~0 (auch voller Hebel),
     * 15-20 m/s Hebel >= 96: 3,4, ab 20 m/s jeder Hebel >= 32: 4-9, Hebel < 32: ~0 -> voller Hebel bis 12 m/s, bei 20 m/s 0,22 (28/127) */
    vm->bal_v0 = 12.0;
    vm->bal_v1 = 20.0;
    vm->bal_lever_hi = 0.22;
}

static const int k_gen_of_cockpit[6] = {1, 2, 3, 2, 1, 2}; /* FUN_0006ABB0 */
/* W719 Zielgeometrie je VT-Typ (B, Laufzeitwerte): m ueber dem Objektursprung (= Boden, Weltbild pos.y), Mittel ueber alle Ticks am Boden bzw.
 * alle Abschuesse in den DIAG-Laeufen GEO_G1-G3/H1-H4 (Mission 0, je 9 Bot-VTs + Host, `LOCBOT-DIAG: Geo`, docs/belege/W719/w719_geo.py):
 * Augenknoten VT+0x39C (Ursprung des Fadenkreuz-Strahls, FUN_000B8B00/FUN_000B4C90; schwankt im Gang +-2-3 m), Zielknoten (FUN_000B0C00: Knoten
 * Modell-Byte +1, Lage je Sicht - Mitte der Lock-Kugel, die der Kandidat des Gegners trifft), Abschusspunkt +0x5C der Geschosse im ersten
 * Flug-Tick (Haupt-/Nebenwaffe). Ohne Abschuss-Messung: Auge - 3,8 m (Median der gemessenen Typen), Neben = Haupt. Typ 4/33/34 nicht spielbar. */
typedef struct lb_geo_row { int type; double eye, aim, muz_main, muz_sub; } lb_geo_row;
static const lb_geo_row k_geo[] = {
    /* Typ, Auge, Zielknoten, Abschuss Haupt, Abschuss Neben; n = Ticks Auge/Zielknoten, Abschuesse Haupt/Neben */
    {  0,  17.8,  13.1,  12.7,  12.7 }, /* n 49839/31793/41/0 */
    {  1,  16.8,  12.1,  11.9,  11.9 }, /* n 13802/6128/26/0 */
    {  2,  18.2,  14.4,  14.4,  14.4 }, /* n 13804/6130/0/0 */
    {  3,  20.7,  17.1,  15.5,  20.6 }, /* n 13131/5802/47/64 */
    {  5,  15.9,  13.1,  12.6,  12.3 }, /* n 13469/6126/28/32 */
    {  6,  17.6,  14.6,  14.2,  13.5 }, /* n 12240/5793/71/36 */
    {  7,  17.1,  13.9,  12.3,  12.3 }, /* n 13125/5792/16/0 */
    {  8,  19.6,  14.8,  13.7,  13.7 }, /* n 21701/14025/19/0 */
    {  9,  18.7,  14.4,  13.3,  13.3 }, /* n 13128/5791/36/0 */
    { 10,  18.6,  16.7,  15.2,  15.2 }, /* n 13137/5798/41/0 */
    { 11,  18.5,  16.8,  14.8,  22.4 }, /* n 9017/3932/12/6 */
    { 12,  18.3,  16.4,  14.5,  22.7 }, /* n 9344/4259/0/8 */
    { 13,  20.8,  18.5,  16.4,  16.4 }, /* n 17250/12163/55/0 */
    { 14,  17.3,  14.4,  13.4,  11.7 }, /* n 15502/10418/38/19 */
    { 15,  18.7,  17.1,  15.0,  15.8 }, /* n 9346/4262/44/18 */
    { 16,  20.2,  17.0,  17.1,  17.1 }, /* n 9015/4261/11/0 */
    { 17,  19.9,  16.9,  17.2,  16.7 }, /* n 8680/3926/14/17 */
    { 18,  20.3,  17.2,  16.5,  30.8 }, /* n 9346/4261/1/39 */
    { 19,  19.8,  16.8,  16.0,  16.0 }, /* n 9344/4261/2/0 */
    { 20,  18.8,  15.8,  15.0,  37.4 }, /* n 12913/6630/0/42 */
    { 21,  23.9,  20.0,  18.7,  18.7 }, /* n 12913/6629/33/0 */
    { 22,  17.2,  14.2,  13.4,  28.5 }, /* n 12913/6630/0/44 */
    { 23,  17.7,  15.2,  13.9,  13.9 }, /* n 20479/14196/0/0 */
    { 24,  19.3,  18.3,  15.3,  15.3 }, /* n 12251/6300/11/0 */
    { 25,  20.6,  16.8,  16.7,  16.7 }, /* n 12231/6287/47/0 */
    { 26,  16.8,  13.4,  12.8,  12.8 }, /* n 12241/6296/11/0 */
    { 27,  17.9,  13.4,  12.3,  13.4 }, /* n 20145/14193/8/11 */
    { 28,  20.4,  17.1,  17.4,  17.4 }, /* n 12241/6293/41/0 */
    { 29,  18.0,  13.5,  16.3,  22.9 }, /* n 8240/8239/46/33 */
    { 30,  17.1,  14.3,  12.6,  12.6 }, /* n 8240/8240/33/0 */
    { 31,  16.5,  13.7,  12.7,  25.8 }, /* n 8240/8239/0/44 */
};

/* Waffen (Haupt, Neben, Chaff in einer Liste) und VT-Typen; 1 = gelesen */
static int lb_fill_tables(bot_map *m)
{
    u32 tab[3], cnt[3];
    int blk, i, n = 0, t;
    double sc;
    for (blk = 0; blk < 3; blk++) {
        tab[blk] = rd32(LB_WTAB + 4u * (u32)blk);
        cnt[blk] = rd32(LB_WCNT + 4u * (u32)blk);
    }
    if (!tab[0] || !tab[1] || cnt[0] == 0 || cnt[0] > 40u || cnt[1] == 0 || cnt[1] > 40u || cnt[2] > 8u ||
        cnt[0] + cnt[1] + cnt[2] > BOT_MAX_WEAPONS)
        return 0;
    { /* Einheit: zur Missionsvorbereitung m bzw. m/s (Lauf S2: 270-ri 180 m/s, 600 m); falls schon skaliert (cm): /100 */
        double rmx = 0.0;
        for (i = 0; i < (int)cnt[0]; i++) {
            double r = rdf(tab[0] + (u32)i * 0x54u + 0x1Cu);
            if (r > rmx) rmx = r;
        }
        sc = rmx > 20000.0 ? 0.01 : 1.0;
    }
    s_lb.n_main = cnt[0];
    s_lb.n_sub = cnt[1];
    s_lb.n_chaff = tab[2] ? cnt[2] : 0;
    for (blk = 0; blk < 3; blk++) {
        for (i = 0; i < (int)cnt[blk] && tab[blk]; i++) {
            u32 w = tab[blk] + (u32)i * 0x54u;
            bot_weapon_data *wd = &m->weapon[n++];
            unsigned traj = rd8(w + 0x50u);
            memset(wd, 0, sizeof *wd);
            wd->is_sub = blk;
            wd->v_proj = rdf(w + 0x04u) * sc;      /* m/s (sc: falls schon cm) */
            wd->gravity = rdf(w + 0x10u) * sc;
            wd->spread_deg = rdf(w + 0x14u) * (180.0 / BOT_PI);
            wd->r_min = rdf(w + 0x18u) * sc;
            wd->r_max = rdf(w + 0x1Cu) * sc;
            wd->damage = (double)(int16_t)rd16(w + 0x24u);
            wd->shots_per_burst = (int)rd16(w + 0x26u);
            wd->burst_ticks = (int)rd16(w + 0x28u);
            wd->pause_ticks = (int)rd16(w + 0x2Au);
            wd->proj_per_shot = (int)rd16(w + 0x2Cu);
            wd->mag = (int)rd16(w + 0x32u);
            wd->mags = (int)rd16(w + 0x34u) + 1;
            wd->traj = (int)traj;
            /* Klassenregeln Datenblatt Kap. 4 (Flugbahntyp +0x50) */
            wd->indirect = (traj == 0u || traj == 4u) && wd->gravity >= 16.0;
            wd->guided = traj == 3u || traj == 8u;
            wd->needs_scope = blk == 0 && traj == 2u && wd->v_proj >= 800.0;
            wd->needs_still = traj == 0x0Eu;
            wd->melee = blk == 1 && traj == 5u;
            wd->area = traj == 10u || wd->indirect;
            wd->energy_req = (wd->melee || wd->needs_still) ? 1.0 : (blk == 1 && traj == 2u && wd->v_proj >= 1000.0) ? 0.9 : 0.0;
            wd->valid = BOT_WD_PROJ | BOT_WD_BURST | BOT_WD_SPREAD | BOT_WD_INDIRECT | BOT_WD_GUIDED | BOT_WD_SCOPE |
                        BOT_WD_STILL | BOT_WD_MELEE | BOT_WD_AREA | BOT_WD_GRAVITY | BOT_WD_ENERGY | BOT_WD_TRAJ;
        }
    }
    m->n_weapons = n;
    m->n_vts = 35;
    for (t = 0; t < 35; t++) {
        u32 e = LB_ENG + (u32)t * 0xC0u;
        bot_vt_data *vd = &m->vt[t];
        double vnom = rdf(e + 0x3Cu);
        unsigned cpt = rd32(e + 0x9Cu);
        memset(vd, 0, sizeof *vd);
        vd->hp = (double)rd16(e + 0x7Cu);
        vd->v_max = vnom * 1.85;                  /* 5. Gang ~1,85 x Nennwert (P1-P3) */
        vd->turn_rate = rdf(e + 0x74u) * 20.0 * 0.85; /* rad/Tick -> rad/s, Laufzeit 0,66-1,0 x eng+0x74 */
        vd->accel = 2.5;
        vd->arm_range = 2.0;                      /* Zielhebel +-127 -> +-2,08 rad */
        vd->arm_rate = 0.0349 * 20.0;             /* 2 Grad/Tick */
        vd->dodge_cost = 0.9;                     /* ~9 von 10 Energie je Seitenschritt */
        vd->gen = k_gen_of_cockpit[cpt < 6u ? cpt : 0];
        vd->role = -1;
        vd->valid = BOT_VD_ACCEL | BOT_VD_ARM | BOT_VD_DODGE | BOT_VD_GEN | BOT_VD_ALLOWED | BOT_VD_CLIMB | BOT_VD_HALFW;
        vd->half_w = 4.0; /* W698: halbe Rumpfbreite (W696 Strahl-DIAG T2b: 1-3 m Luecke bei 16 m Mittenabstand quer, ~4 m) */
        vd->lock_r = rdf(0x276D8Cu + (u32)t * 0x20u) / 100.0; /* W717: Lock-Radius als Ziel (FUN_000B4C90, cm; 7-13 m, Typ 4 leer) */
        if (vd->lock_r > 0.5 && vd->lock_r < 50.0) vd->valid |= BOT_VD_LOCKR;
        {   /* W719: Zielgeometrie je Typ (Tabelle k_geo) */
            size_t g;
            for (g = 0; g < sizeof k_geo / sizeof k_geo[0]; g++)
                if (k_geo[g].type == t) {
                    vd->eye_h = k_geo[g].eye;
                    vd->aim_h = k_geo[g].aim;
                    vd->muzzle_h[0] = k_geo[g].muz_main;
                    vd->muzzle_h[1] = k_geo[g].muz_sub;
                    vd->valid |= BOT_VD_GEO;
                }
        }
        vd->climb = 0.48; /* W663 Gangprobe G2: 0,35-0,5 im 2. Gang befahren, >= 0,5 nie (alle VTs) */
        if (t < 32) {
            u32 rec = LB_ROLES + (u32)t * 0x18u, lm = rd32(rec), ls = rd32(rec + 4u);
            int k;
            for (k = 0; lm && k < 24; k++) {
                unsigned id = rd8(lm + (u32)k);
                if (id == 0xFFu) break;
                if (id < s_lb.n_main) vd->allowed |= (uint64_t)1 << id;
            }
            for (k = 0; ls && k < 24; k++) {
                unsigned id = rd8(ls + (u32)k);
                if (id == 0xFFu) break;
                if (id < s_lb.n_sub) vd->allowed |= (uint64_t)1 << (s_lb.n_main + id);
            }
            if (lm || ls) {
                vd->role = (int)rd8(rec + 0x13u);
                vd->valid |= BOT_VD_ROLE;
            }
        }
        if (!vd->allowed) vd->hp = 0.0; /* nicht spielbar (Dammy, 32-34) */
    }
    m->vm = s_map.vm;
    lb_vmodel(&m->vm);
    m->valid |= BOT_M_WEAPONS | BOT_M_VTS | BOT_M_VMODEL;
    return 1;
}

static uint16_t lb_game_wid(int slotblk, uint16_t idx) /* Index in bot_map.weapon -> Waffen-ID des Spiels */
{
    if (idx == BOT_NONE) return 0xFFFFu;
    if (slotblk == 0) return idx < s_lb.n_main ? idx : 0xFFFFu;
    return (idx >= s_lb.n_main && idx < s_lb.n_main + s_lb.n_sub) ? (uint16_t)(idx - s_lb.n_main) : 0xFFFFu;
}
static uint16_t lb_map_wid(int s, unsigned id) /* Waffen-ID des Spiels in Slot s -> Index */
{
    if (id == 0xFFFFu) return BOT_NONE;
    if (s < 3) return id < s_lb.n_main ? (uint16_t)id : BOT_NONE;
    return id < s_lb.n_sub ? (uint16_t)(s_lb.n_main + id) : BOT_NONE;
}

/* ================= Missionsstart: Plaetze, Seiten, VT, Waffen, Name ================= */
typedef void(__cdecl *fn1_t)(u32);
typedef void(__cdecl *fn0_t)(void);
typedef int(__cdecl *fni_t)(int);

/* DIAG W668: FNV-1a ueber Bytes (Pruefsummen der Weltteile, loc_bots_diag=2) */
static u32 lb_fnv(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    u32 h = 2166136261u;
    size_t i;
    for (i = 0; i < n; i++) { h ^= b[i]; h *= 16777619u; }
    return h;
}

static u32 lb_mix(u32 a, u32 b)
{
    u32 h = 2166136261u ^ a;
    h *= 16777619u;
    h ^= b;
    h *= 16777619u;
    h ^= h >> 15;
    return h;
}

/* Fiche-Name im Pilotblock (W662, Lauf S2 loc_bots_diag: Testpilot AAA ab Pilot+0x28, Feld bis +0x3A frei; 15 Zeichen + 0) */
#define LB_PILOT_NAME 0x28u
#define LB_PILOT_NAME_LEN 16

static void lb_set_name(uint8_t *pd, const char *name)
{
    char buf[LB_PILOT_NAME_LEN];
    memset(buf, 0, sizeof buf);
    strncpy_s(buf, sizeof buf, name, _TRUNCATE);
    memcpy(pd + LB_PILOT_NAME, buf, LB_PILOT_NAME_LEN);
}

/* DIAG (loc_bots_diag): druckbare Stellen im Pilotblock des Hosts (synthetischer Testpilot), um das Namensfeld zu finden */
static void lb_diag_pilot(const uint8_t *pd)
{
    int i = 0, k_diag_w, t;
    for (t = 0; t < s_map.n_vts; t++)
        HLOG_I("LOCBOT-DIAG: VT%d hp %.0f v %.1f turn %.3f role %d gen %d at %d allowed %08X%08X", t, s_map.vt[t].hp,
               s_map.vt[t].v_max, s_map.vt[t].turn_rate, s_map.vt[t].role, s_map.vt[t].gen, s_map.vcaps[t].archetype,
               (u32)(s_map.vt[t].allowed >> 32), (u32)s_map.vt[t].allowed);
    {
        char hx[200];
        int o = 0, k;
        for (k = 0x20; k < 0x50; k++) o += _snprintf_s(hx + o, sizeof hx - (size_t)o, _TRUNCATE, "%02X", pd[k]);
        HLOG_I("LOCBOT-DIAG: Pilot+0x20..0x4F %s", hx);
    }
    for (k_diag_w = 0; k_diag_w < s_map.n_weapons; k_diag_w++) {
        const bot_weapon_data *wd = &s_map.weapon[k_diag_w];
        const bot_weapon_caps *wc = &s_map.wcaps[k_diag_w];
        HLOG_I("LOCBOT-DIAG: W%d sub %d v %.1f g %.1f r %.0f-%.0f dmg %.0f S %d/%d/%d P %d mag %dx%d traj %d -> cls %d use %d "
               "reff %.0f dps %.0f", k_diag_w, wd->is_sub, wd->v_proj, wd->gravity, wd->r_min, wd->r_max, wd->damage,
               wd->shots_per_burst, wd->burst_ticks, wd->pause_ticks, wd->proj_per_shot, wd->mag, wd->mags, wd->traj, wc->cls,
               wc->usable, wc->r_eff, wc->dps);
    }
    while (i < 0x2A4) {
        int j = i;
        while (j < 0x2A4 && pd[j] >= 0x20 && pd[j] < 0x7F) j++;
        if (j - i >= 3) {
            char t[40];
            int n = j - i < 39 ? j - i : 39;
            memcpy(t, pd + i, (size_t)n);
            t[n] = 0;
            HLOG_I("LOCBOT-DIAG: Pilot+0x%03X len %d '%s'", i, j - i, t);
        }
        i = j + 1;
    }
}

/* Ausruestung waehlen (deterministisch: Seed, Platz, Spieltabellen) */
static void lb_choose(lb_bot_t *b, int idx, int conquest, int player_vt)
{
    static const int k_rot[] = {BOT_AT_LIGHT, BOT_AT_MEDIUM, BOT_AT_SNIPER, BOT_AT_BASIC, BOT_AT_SUPPORT, BOT_AT_ASSAULT,
                                BOT_AT_SCOUT, BOT_AT_MEDIUM, BOT_AT_LIGHT};
    const bot_profile *pr = bot_profile_builtin(b->prof);
    uint64_t allow = 0;
    int t, vt = -1;
    const char *list = g_cfg.loc_bots_vt;
    int gensel = b->vtsel >= LBR_VT_GEN1 && b->vtsel <= LBR_VT_GEN3, preset;
    (void)player_vt;
    for (t = 0; t < s_map.n_vts && t < 35; t++) {
        u32 price = rd32(LB_ENG + (u32)t * 0xC0u + 0xA0u);
        if (s_map.vt[t].hp <= 0.0) continue;
        /* Zufall im Conquest: guenstige VTs (die Seite verliert je Zerstoerung den Preis, LOC_BOT §13). Bei gewaehlter
         * Generation gilt die Generation: das erste Ausruecken geht immer (Gen-Wert 70/100/120 > Preis 20/65/100). */
        if (conquest && !gensel && price > 45u) continue;
        if (s_map.vt[t].hp > 6500.0) continue; /* Festungen (12000/15000 LP) nur als Einzel-VT */
        allow |= (uint64_t)1 << t;
    }
    if (gensel) { /* W668: nur VTs der gewaehlten Generation (sonst wie zufaellig) */
        uint64_t g = 0;
        for (t = 0; t < s_map.n_vts && t < 35; t++)
            if (((allow >> t) & 1u) && s_map.vt[t].gen == b->vtsel) g |= (uint64_t)1 << t;
        if (g) allow = g;
    }
    if (list && list[0]) { /* feste Liste "5,10,8" (Komma), -1 = automatisch */
        int k = 0, want = -1;
        const char *p = list;
        while (*p) {
            int v = atoi(p);
            if (k == idx) { want = v; break; }
            while (*p && *p != ',') p++;
            if (*p == ',') p++;
            k++;
        }
        if (want < 0 && k > 0 && list[0]) { /* kuerzere Liste: zyklisch */
            int cnt = 1;
            for (p = list; *p; p++) cnt += *p == ',';
            p = list;
            for (k = 0; k < idx % cnt; k++) { while (*p && *p != ',') p++; if (*p == ',') p++; }
            want = atoi(p);
        }
        if (want >= 0 && want < s_map.n_vts && s_map.vt[want].hp > 0.0) vt = want;
    }
    if (vt < 0 && b->vtsel == LBR_VT_SINGLE && b->vtype >= 0 && b->vtype < s_map.n_vts && s_map.vt[b->vtype].hp > 0.0)
        vt = b->vtype; /* W705: Einzel-VT der Liste (vom Host gewaehlt, gilt in jedem Modus) */
    if (vt < 0) {
        int at = k_rot[(idx + (int)(b->seed % 3u)) % (int)(sizeof k_rot / sizeof k_rot[0])];
        vt = bot_pick_vt_mask(at, &s_map, pr, b->seed, b->slot, allow);
    }
    if (vt < 0) vt = 5;
    b->vt = vt;
    b->arche = s_map.vcaps[vt].archetype;
    /* W705: Waffen aus der Preset-Tabelle - Einzel-VT mit dem gewaehlten Preset, sonst ein passendes nach Seed; nur wenn
     * jede Waffe in den echten Spieltabellen erlaubt ist, sonst wie bisher eigene Wahl */
    preset = (b->vtsel == LBR_VT_SINGLE && vt == b->vtype) ? b->preset : lbl_pick_auto(vt, b->seed);
    b->preset = -1;
    if (lbl_to_slots(vt, preset, (int)s_lb.n_main, (int)s_lb.n_sub,
                     (s_map.vt[vt].valid & BOT_VD_ALLOWED) ? s_map.vt[vt].allowed : ~(uint64_t)0, b->wpn, BOT_NONE))
        b->preset = preset;
    else
        bot_pick_loadout(&s_map, vt, pr, b->seed, b->slot, 2, 2, b->wpn);
    if (b->wpn[0] == BOT_NONE) { /* Rueckfall: erste Haupt-/Nebenwaffe aus der Liste des Typs (nie ohne Waffe) */
        u32 rec = LB_ROLES + (u32)vt * 0x18u, lm = rd32(rec), ls = rd32(rec + 4u);
        unsigned id0 = lm ? rd8(lm) : 0xFFu, id1 = ls ? rd8(ls) : 0xFFu;
        if (id0 < s_lb.n_main) b->wpn[0] = (uint16_t)id0;
        if (id1 < s_lb.n_sub && b->wpn[3] == BOT_NONE) b->wpn[3] = (uint16_t)(s_lb.n_main + id1);
    }
    if (b->wpn[3] == BOT_NONE) { /* das Spiel braucht eine Nebenwaffe (Lauf S1/S2: Absturz @0xBCF83 im VT-Init ohne) */
        u32 ls = rd32(LB_ROLES + (u32)vt * 0x18u + 4u);
        unsigned id1 = ls ? rd8(ls) : 0xFFu;
        if (id1 < s_lb.n_sub) b->wpn[3] = (uint16_t)(s_lb.n_main + id1);
    }
    { /* Zuladung: Summe Gewicht (+0x38) <= STD (eng+0xB4), sonst letzte Nebenwaffe, dann zweite Hauptwaffe weg */
        u32 std = rd32(LB_ENG + (u32)vt * 0xC0u + 0xB4u);
        int s, guard;
        for (guard = 0; guard < 3; guard++) {
            u32 sum = 0;
            for (s = 0; s < 6; s++) {
                uint16_t gid = lb_game_wid(s < 3 ? 0 : 1, b->wpn[s]);
                if (gid != 0xFFFFu) sum += rd8(rd32(LB_WTAB + (s < 3 ? 0u : 4u)) + (u32)gid * 0x54u + 0x38u);
            }
            if (std == 0 || sum <= std) break;
            if (b->wpn[4] != BOT_NONE) b->wpn[4] = BOT_NONE;
            else if (b->wpn[1] != BOT_NONE) b->wpn[1] = BOT_NONE;
            else break;
        }
    }
}

/* 1 = Bots vorbereitet. Baut Pilot und VT-Block je Bot-Platz aus dem Eintrag des Hosts (Platz 0). */
static int lb_prepare(void)
{
    int me = (int)rd32(LB_ME), mode = (int)rd32(LB_GMODE), i, n = 0, conquest, pside, hvt, e, src = 0, role = 0;
    int occ[10], aslot[LBR_MAX], aside[LBR_MAX];
    lbr_roster ros;
    u32 P = rd32(LB_PEERS), N = rd32(LB_NET), op = rd32(LB_OWNPILOT);
    const char *why = NULL;
    memset(&s_lb, 0, sizeof s_lb);
    if (rd8(LB_MODE_PTR) != 2u) why = "kein System Link";
    else if (!loc_rb_input_hooked()) why = "Eingabeschicht fehlt (loc_rb_input=0 oder nicht installiert)";
    else if (!P || !N || !op) why = "Spielertabelle fehlt";
    else if (me < 0 || me > 9) why = "eigener Platz unbekannt";
    if (why) {
        HLOG_I("LOCBOT: aus (%s) - Original laeuft weiter", why);
        return 0;
    }
    /* W668: Bots aus der Liste des Matches (Host: eigene, Beitretender: die des Hosts, loc_rulenet.c) - auf allen Clients
     * gleich; Seed vom Host. Freie Plaetze in Reihenfolge, Conquest/CTC hoechstens 5 VTs je Seite (Menschen zaehlen mit). */
    loc_rule_bots_get(&ros, &src, &role);
    s_lb.seed = ros.seed;
    loc_rule_bots_applied(&ros); /* auch leer: Gegenprobe in der Mission vergleicht die angewandte Liste */
    if (ros.n <= 0) {
        HLOG_I("LOCBOT: keine Bots in der Liste (Quelle %s) - Original laeuft weiter", lbr_src_name(src));
        return 0;
    }
    memset(&s_map, 0, sizeof s_map);
    if (!lb_fill_tables(&s_map) || bot_mission_init(&s_map, ros.seed) != 0) {
        HLOG_W("LOCBOT: aus (Waffen-/VT-Tabellen nicht lesbar) - Original laeuft weiter");
        return 0;
    }
    s_lb.mode = mode;
    s_lb.me = me;
    conquest = mode == 0;
    pside = (int)(rd8(op + 0x24u) & 1u);
    s_lb.player_side = pside;
    hvt = (int)rd16(N + 0x1F70u + 2u);
    for (i = 0; i <= 9; i++) /* Menschen (Seite) und freie Plaetze */
        occ[i] = (i == me || ((fni_t)(uintptr_t)LB_FN_CONN)(i) || ((fni_t)(uintptr_t)LB_FN_OCC)(i))
                     ? (int)(rd8(P + 0x4Cu + (u32)i * 0x300u + 0x24u) & 1u) : -1;
    /* Seiten der Liste gelten relativ zum HOST (Platz 0), nicht zum eigenen Platz - sonst setzt ein Beitretender auf der
     * anderen Seite die Gegner des Hosts auf die Seite des Hosts (Zwei-Client-Lauf T2: Desync ab Lockstep-Rahmen 300) */
    lbr_assign(&ros, occ, lbr_host_side(occ, pside), mode == 1, aslot, aside);
    for (e = 0; e < ros.n && n < LB_MAXB; e++) {
        const lbr_bot *rb = &ros.b[e];
        lb_bot_t *b;
        if (aslot[e] < 0) continue; /* ohne Platz (voll bzw. Seite voll) */
        b = &s_lb.b[n];
        b->slot = aslot[e];
        b->seed = lb_mix(s_lb.seed, (u32)b->slot);
        b->prof = rb->skill;
        b->vtsel = rb->vt;
        b->vtype = rb->vt == LBR_VT_SINGLE ? rb->vtype : -1; /* W705 */
        b->preset = rb->vt == LBR_VT_SINGLE ? rb->preset : 0;
        b->side = aside[e];
        if (g_cfg.loc_bots_skill_side1 >= 0 && b->side == 1) /* DIAG W663 (Labor): andere Stufe fuer Seite 1 */
            b->prof = g_cfg.loc_bots_skill_side1 > BOT_PROFILE_REF ? BOT_PROFILE_REF : g_cfg.loc_bots_skill_side1; /* W691: 3 = Godlike, 4 = Referenz */
        _snprintf_s(b->name, sizeof b->name, _TRUNCATE, "%s%s", g_cfg.loc_bots_tag ? "BOT-" : "[BOT] ",
                    k_callsigns[(lb_mix(s_lb.seed, 77u) + (u32)n) % (sizeof k_callsigns / sizeof k_callsigns[0])]);
        lb_choose(b, n, conquest, hvt);
        b->last_fired_slot = -1;
        n++;
    }
    if (n < ros.n)
        HLOG_I("LOCBOT: nur %d von %d Bots - %d ohne Platz (keine freien Plaetze bzw. Seite voll)", n, ros.n, ros.n - n);
    (void)role;
    if (!n) return 0;
    __try {
        const uint8_t *ps = (const uint8_t *)(uintptr_t)(P + 0x4Cu);
        const uint8_t *vs = (const uint8_t *)(uintptr_t)(N + 0x1F70u);
        if (g_cfg.loc_bots_diag) lb_diag_pilot(ps);
        for (i = 0; i < n; i++) {
            lb_bot_t *b = &s_lb.b[i];
            uint8_t *pd = (uint8_t *)(uintptr_t)(P + 0x4Cu + (u32)b->slot * 0x300u);
            uint8_t *vd = (uint8_t *)(uintptr_t)(N + 0x1F70u + (u32)b->slot * 0x19Cu);
            int s;
            memcpy(pd, ps, 0x2A4u);
            memcpy(vd, vs, 0x19Cu);
            pd[0x24] = (uint8_t)b->side;
            if (g_cfg.loc_bots_name) lb_set_name(pd, b->name);
            *(uint16_t *)(vd + 0) = (uint16_t)b->slot;
            *(uint16_t *)(vd + 2) = (uint16_t)b->vt;
            for (s = 0; s < 6; s++) *(uint16_t *)(vd + 8 + 2 * s) = lb_game_wid(s < 3 ? 0 : 1, b->wpn[s]);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        HLOG_W("LOCBOT: aus (Spielertabelle nicht lesbar) - Original laeuft weiter");
        return 0;
    }
    s_lb.n = n;
    if (g_cfg.loc_bots_player > 0) { /* DIAG nur Solo-Labor: kein anderer Mensch verbunden */
        int other = 0;
        for (i = 0; i <= 9; i++)
            if (i != me && ((fni_t)(uintptr_t)LB_FN_CONN)(i)) other = 1;
        if (!other) {
            lb_bot_t *b = &s_lb.pb;
            memset(b, 0, sizeof *b);
            b->slot = me;
            b->side = pside;
            b->vt = hvt >= 0 && hvt < 35 ? hvt : 5;
            b->arche = s_map.vcaps[b->vt].archetype;
            b->prof = g_cfg.loc_bots_player == 7 ? BOT_PROFILE_REF : /* W717: Testfolge Mensch auf der Referenz */
                      g_cfg.loc_bots_player >= 2 ? (g_cfg.loc_bots_player - 2 > BOT_PROFILE_REF ? BOT_PROFILE_ACE : g_cfg.loc_bots_player - 2) : 0; /* W691: Profil + 2 (5 = Godlike, 6 = Referenz) */
            b->seed = lb_mix(s_lb.seed, 0xA11CEu);
            b->last_fired_slot = -1;
            s_lb.pl_on = 1;
            HLOG_I("LOCBOT: DIAG eigener Platz %d von der KI (loc_bots_player=%d, VT %d)", me, g_cfg.loc_bots_player, b->vt);
        }
    }
    return 1;
}

static void __cdecl lb_fiche_call(u32 fiche)
{
    s_prep = 0;
    if (s_inst) s_prep = lb_prepare(); /* W668: Bots kommen aus der Liste des Hosts (auch ohne eigenes loc_bots) */
    ((fn1_t)(uintptr_t)LB_FN_FICHE)(fiche);
}

static void __cdecl lb_mask_call(void)
{
    int k, top = 0;
    u32 m;
    ((fn0_t)(uintptr_t)LB_FN_MASK)();
    s_cost_n = 0;
    s_lb.active = 0;
    s_lb.map_ok = 0;
    s_lb.trk_have = 0;
    InterlockedExchange(&s_hud_n, 0);
    if (!s_prep) return;
    s_prep = 0;
    m = rd32(LB_MASK);
    for (k = 0; k < s_lb.n; k++) {
        m |= 1u << s_lb.b[k].slot;
        if (s_lb.b[k].slot + 1 > top) top = s_lb.b[k].slot + 1;
    }
    *(volatile u32 *)(uintptr_t)LB_MASK = m;
    if ((int)rd32(LB_NPL) < top) *(volatile u32 *)(uintptr_t)LB_NPL = (u32)top;
    s_lb.active = 1;
    InterlockedExchange(&s_hud_n, s_lb.n);
    HLOG_I("LOCBOT: an - %d Bots, Modus %d, Seed %08X, Profil %d; Maske 0x%03X, Spielerzahl %u, eigener Platz %u Seite %d",
           s_lb.n, s_lb.mode, s_lb.seed, g_cfg.loc_bots_skill, rd32(LB_MASK), rd32(LB_NPL), rd32(LB_ME), s_lb.player_side);
    for (k = 0; k < s_lb.n; k++) {
        lb_bot_t *b = &s_lb.b[k];
        HLOG_I("LOCBOT: Bot %d Platz %d Seite %d VT %d (Wahl %d) Preset %d Archetyp %d Profil %d Waffen %d/%d/%d %d/%d/%d", k,
               b->slot, b->side, b->vt, b->vtsel, b->preset, b->arche, b->prof, (int)(int16_t)lb_game_wid(0, b->wpn[0]), (int)(int16_t)lb_game_wid(0, b->wpn[1]),
               (int)(int16_t)lb_game_wid(0, b->wpn[2]), (int)(int16_t)lb_game_wid(1, b->wpn[3]),
               (int)(int16_t)lb_game_wid(1, b->wpn[4]), (int)(int16_t)lb_game_wid(1, b->wpn[5]));
    }
}

static int __cdecl lb_occ_call(int i)
{
    int r = ((fni_t)(uintptr_t)LB_FN_OCC)(i);
    if (!r && s_lb.active && lb_find(i)) return 1;
    return r;
}

void loc_bot_off(const char *why)
{
    int k;
    if (!s_lb.active) return;
    s_lb.active = 0;
    for (k = 0; k < s_lb.n; k++) *(volatile u32 *)(uintptr_t)LB_MASK &= ~(1u << s_lb.b[k].slot);
    InterlockedExchange(&s_hud_n, 0);
    HLOG_W("LOCBOT: aus (%s) - %d Bot-Plaetze aus der Teilnehmermaske", why, s_lb.n);
}

/* ---- Regelung: Bot-Plaetze "so weit wie ich" (verschiebt weder kleinsten noch groessten Fuellstand) ---- */
static void lb_log(int final);

void __cdecl loc_bot_reg(void)
{
    u32 n, me;
    int k;
    if (!s_lb.active) return;
    me = rd32(LB_ME);
    if (!s_lb.ended && rd32(0x3068E0u) != 0u) { /* Missionsende gesetzt (FUN_00029C60): Schlusszeilen (nur Zahlen) */
        s_lb.ended = 1;
        HLOG_I("LOCBOT: Missionsende Code %u Tick %u (Desync %u, Stau %u, Masken-UND 0x%X, Maske 0x%X, Punkte %u/%u)",
               rd32(0x306FC8u), rd32(LB_TICK), rd32(0x306790u), rd32(0x306900u), rd32(0x306F1Cu), rd32(LB_MASK),
               rd32(0x3068D4u), rd32(0x3068D8u));
        lb_log(1);
    }
    if (!s_lb.ended && s_lb.map_ok) { /* Zwischenstand nach Spieltick: bis 1200 alle 200, danach alle 1200 Ticks (DIAG: immer alle 200, W685) */
        static u32 s_last_log;
        u32 tk = rd32(LB_TICK);
        if (tk && tk != s_last_log && tk % 200u == 0u && (tk <= 1200u || tk % 1200u == 0u || g_cfg.loc_bots_diag)) {
            s_last_log = tk;
            lb_log(0);
        }
    }
    if (g_cfg.loc_bots_diag && me <= 9u && !s_lb.ended) { /* DIAG: eigener VT bekommt "raus" (VT+0x98 Bit 19) - Ursache */
        static u32 s_prev98;
        u32 v = lb_vt((int)me), f98 = rd32(v + 0x98u);
        if ((f98 ^ s_prev98) & 0x02080000u)
            HLOG_I("LOCBOT-DIAG: eigener VT Flags 98=%08X 9C=%08X A0=%08X 9C8=%08X 9CC=%08X 878=%d Tick %u Status27CFEC=%u",
                   f98, rd32(v + 0x9Cu), rd32(v + 0xA0u), rd32(v + 0x9C8u), rd32(v + 0x9CCu), (int)rd32(v + 0x878u),
                   rd32(LB_TICK), rd32(0x27CFCCu) ? rd32(rd32(0x27CFCCu) + 4u) : 0xFFFFFFFFu); /* 1.01 PTR 0x27CFEC - 0x20 */
        s_prev98 = f98;
    }
    n = rd32(LB_NET);
    me = rd32(LB_ME);
    if (!n || me > 9u) return;
    __try {
        int own = *(volatile int *)(uintptr_t)(n + 0x5180u + me * 4u);
        for (k = 0; k < s_lb.n; k++) *(volatile int *)(uintptr_t)(n + 0x5180u + (u32)s_lb.b[k].slot * 4u) = own;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

/* ================= W663: Hindernisraster aus der Kollision des Spiels ================= */
/* FUN_00094B90 (cdecl, 6 Argumente; Aufrufer z. B. Hindernissonde FUN_000B47E0): Strahl von -> nach (f32 x3, cm),
 * arg4 = Klassenmaske, arg5 = ignoriertes Objekt, arg6 = Flags; Rueckgabe != 0 = Treffer. Fuer die Klasse 0x80000000
 * (wie die Sonde) liegt der Ergebnissatz bei 0x57BAF8: +0 Trefferpunkt (f32 x3, cm), +0x54 Normale y, +0x60 Objekt-
 * Index (0x7FFF = Gelaende). Flags 0: nur Objekte (waagerecht wirksam, Sonde); Flags 0x1200: auch Gelaende (senkrecht).
 * Objekte mit Flag 0x400 (Objekt +0x2C) sind fuer die Sonde kein Hindernis. Die Ergebnis-Globals ueberschreibt das
 * Spiel bei jedem eigenen Strahl neu; der Aufruf aendert keinen Spielzustand (ignoriertes Objekt wird zurueckgesetzt).
 * W724: Aufruf nur ueber loc_ray_cast (loc_ray.c: Koordinaten endlich und im Bereich, sonst kein Aufruf). */
#define LB_RAY_REC 0x57BAF8u /* Ergebnissatz Klasse 0x80000000 */
#define LB_RAY_NY (LB_RAY_REC + 0x54u)
#define LB_RAY_OBJ (LB_RAY_REC + 0x60u)
#define LB_SCAN_H 5.0       /* Strahlhoehe ueber Boden wie die Sonde (500 cm) */
#define LB_SCAN_SEG 100.0   /* Strahlstueck (m), Enden folgen dem Gelaende */

/* W696: Karten ohne Gelaende (Stage +0x84 -> [0x306FCC] = 0, Karten 04/14/16 = Missionen 17/11/15): das Spiel legt das
 * Raster an, liest aber nichts ein (FUN_0002F460) - alles 0; FUN_000306A0 und der Gelaendeteil des Strahls (FUN_000938A0)
 * liefern dort 0 bzw. nichts, Boden und Waende sind Objektgeometrie. Dann gilt das eigene Strahlraster (lb_ground_rays). */
#define LB_GND_ON 0x306FCCu
static int s_gnd_ray; /* 1 = s_map.height aus senkrechten Strahlen (gleiches Gitter wie das Spielraster) */

static double lb_ground_game(double x, double z) /* Bodenhoehe (m) aus dem vollen Raster des Spiels (50 m), bilinear */
{
    u32 hg = rd32(LB_HGT), gw = rd32(LB_GW), gh = rd32(LB_GH);
    double fx = x / 50.0, fz = z / 50.0, r = 0.0;
    int i, j;
    if (s_gnd_ray) { /* W696: eigenes Strahlraster (Schritt 1, Zelle 50 m, Ursprung 0) */
        gw = (u32)s_map.hw;
        gh = (u32)s_map.hh;
        if (gw < 2u || gh < 2u) return 0.0;
        if (fx < 0.0) fx = 0.0;
        if (fz < 0.0) fz = 0.0;
        if (fx > gw - 1.001) fx = gw - 1.001;
        if (fz > gh - 1.001) fz = gh - 1.001;
        i = (int)fx;
        j = (int)fz;
        fx -= i;
        fz -= j;
        return (s_map.height[j * gw + i] * (1 - fx) + s_map.height[j * gw + i + 1] * fx) * (1 - fz) +
               (s_map.height[(j + 1) * gw + i] * (1 - fx) + s_map.height[(j + 1) * gw + i + 1] * fx) * fz;
    }
    if (!hg || gw < 2u || gh < 2u) return 0.0;
    if (fx < 0.0) fx = 0.0;
    if (fz < 0.0) fz = 0.0;
    if (fx > gw - 1.001) fx = gw - 1.001;
    if (fz > gh - 1.001) fz = gh - 1.001;
    i = (int)fx;
    j = (int)fz;
    fx -= i;
    fz -= j;
    __try {
        const float *h = (const float *)(uintptr_t)hg;
        r = ((h[j * gw + i] * (1 - fx) + h[j * gw + i + 1] * fx) * (1 - fz) +
             (h[(j + 1) * gw + i] * (1 - fx) + h[(j + 1) * gw + i + 1] * fx) * fz) / 100.0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { r = 0.0; }
    return r;
}

typedef struct {
    int ign, nvt, vtobj[10];
    int nray, nhit, nskip, nfill;
} lb_scan_t;

/* Strahl a -> b (m); 1 = Hindernis-Objekt getroffen (Trefferpunkt hx/hz), VTs und Flag-0x400-Objekte zaehlen nicht */
static int lb_hray(lb_scan_t *sc, double ax, double ay, double az, double bx, double by, double bz, double *hx, double *hz)
{
    float a[3], b[3];
    u32 o;
    int k, fl;
    a[0] = (float)(ax * 100.0); a[1] = (float)(ay * 100.0); a[2] = (float)(az * 100.0);
    b[0] = (float)(bx * 100.0); b[1] = (float)(by * 100.0); b[2] = (float)(bz * 100.0);
    sc->nray++;
    if (!loc_ray_cast(a, b, 0, 0x80000000u, sc->ign, 0)) return 0;
    o = rd32(LB_RAY_OBJ) & 0xFFFFu;
    *hx = rdf(LB_RAY_REC) / 100.0;
    *hz = rdf(LB_RAY_REC + 8u) / 100.0;
    if (o == 0x7FFFu) return 0;
    for (k = 0; k < sc->nvt; k++)
        if (sc->vtobj[k] == (int)o) { sc->nskip++; return 2; }
    fl = (int)rd32(rd32(LB_OBJT) + o * 0x60u + 0x2Cu);
    if (fl & 0x400) { sc->nskip++; return 2; }
    sc->nhit++;
    return 1;
}

static void lb_occ_mark(double x, double z, int v)
{
    int i = (int)floor((x - s_map.o_x0) / s_map.o_cell), j = (int)floor((z - s_map.o_z0) / s_map.o_cell);
    if (i < 0 || j < 0 || i >= s_map.ow || j >= s_map.oh) return;
    if (s_map.occ[j * s_map.ow + i] < v) s_map.occ[j * s_map.ow + i] = (uint8_t)v;
}

/* Eine Abtastlinie (Richtung dx/dz = Einheitsachse) von (x, z) ueber die Laenge len: Strahlstuecke 5 m ueber Boden;
 * jeder Treffer markiert die Zelle (Hoehe ueber kurze Strahlen in 15/30 m) und die Suche geht 1 m dahinter weiter. */
static void lb_scan_vts(lb_scan_t *sc) /* VT-Objekte (zaehlen nicht als Hindernis/Boden), erstes wird ignoriert */
{
    int k;
    memset(sc, 0, sizeof *sc);
    for (k = 0; k < 10; k++) {
        u32 o = rd32(lb_vt(k) + 0xCu);
        if (o) sc->vtobj[sc->nvt++] = (int)(int16_t)rd16(o + 0x30u);
    }
    if (sc->nvt) sc->ign = sc->vtobj[0];
}

static void lb_scan_line(lb_scan_t *sc, double x, double z, double dx, double dz, double len)
{
    double t = 0.0;
    int guard = 0;
    while (t < len && guard++ < 4000) {
        double l = len - t < LB_SCAN_SEG ? len - t : LB_SCAN_SEG, ax = x + dx * t, az = z + dz * t, bx = ax + dx * l, bz = az + dz * l;
        double hx, hz;
        int r = lb_hray(sc, ax, lb_ground_game(ax, az) + LB_SCAN_H, az, bx, lb_ground_game(bx, bz) + LB_SCAN_H, bz, &hx, &hz);
        if (!r) { t += l; continue; }
        {
            double th = (hx - x) * dx + (hz - z) * dz, g = lb_ground_game(hx, hz), qx, qz;
            if (th < t - 0.5 || th > t + l + 0.5) th = t + l * 0.5; /* Trefferpunkt unplausibel: Stueckmitte */
            if (r == 1) {
                int v = 8;
                if (lb_hray(sc, hx - dx * 4.0, g + 15.0, hz - dz * 4.0, hx + dx * 4.0, g + 15.0, hz + dz * 4.0, &qx, &qz) == 1) {
                    v = 20;
                    if (lb_hray(sc, hx - dx * 4.0, g + 30.0, hz - dz * 4.0, hx + dx * 4.0, g + 30.0, hz + dz * 4.0, &qx, &qz) == 1) v = 40;
                }
                lb_occ_mark(x + dx * th, z + dz * th, v);
            }
            t = th + 1.0;
        }
    }
}

/* Hindernisraster: Zeilen in x und z, je in beide Richtungen (alle vier Seiten eines Gebaeudes), Zellen 10 m; ueber
 * Wasser senkrechte Strahlen mit Gelaende (Flags 0x1200): flache Objekt-Oberseite ueber dem Wasserspiegel = Bruecke.
 * Deterministisch: nur statische Geometrie, auf allen Clients zur selben Entnahme (erste Bot-Entnahme). */
static void lb_scan(void)
{
    lb_scan_t sc;
    int i, j, k, nobj = 0, ndeck = 0;
    double ext, x0, z0, x1, z1;
    LARGE_INTEGER t0, t1, fq;
    s_map.valid &= ~BOT_M_OCC;
    if (!g_cfg.loc_bots_scan || !(s_map.valid & BOT_M_ZONE)) return;
    lb_scan_vts(&sc);
    x0 = s_map.zone_x0; z0 = s_map.zone_z0; x1 = s_map.zone_x1; z1 = s_map.zone_z1;
    ext = (x1 - x0) > (z1 - z0) ? (x1 - x0) : (z1 - z0);
    s_map.o_cell = ext / BOT_OCC_MAX > 10.0 ? ext / BOT_OCC_MAX : 10.0;
    s_map.ow = (int)((x1 - x0) / s_map.o_cell) + 1;
    s_map.oh = (int)((z1 - z0) / s_map.o_cell) + 1;
    if (s_map.ow > BOT_OCC_MAX) s_map.ow = BOT_OCC_MAX;
    if (s_map.oh > BOT_OCC_MAX) s_map.oh = BOT_OCC_MAX;
    s_map.o_x0 = x0;
    s_map.o_z0 = z0;
    memset(s_map.occ, 0, sizeof s_map.occ);
    QueryPerformanceCounter(&t0);
    __try {
        double wx = s_map.ow * s_map.o_cell, wz = s_map.oh * s_map.o_cell;
        for (j = 0; j < s_map.oh && !s_gnd_ray; j++) { /* W698: Karten ohne Gelaende tastet lb_layers je Ebene ab */
            double z = z0 + (j + 0.5) * s_map.o_cell;
            lb_scan_line(&sc, x0, z, 1.0, 0.0, wx);
            lb_scan_line(&sc, x0 + wx, z, -1.0, 0.0, wx);
        }
        for (i = 0; i < s_map.ow && !s_gnd_ray; i++) {
            double x = x0 + (i + 0.5) * s_map.o_cell;
            lb_scan_line(&sc, x, z0, 0.0, 1.0, wz);
            lb_scan_line(&sc, x, z0 + wz, 0.0, -1.0, wz);
        }
        if (!s_gnd_ray) { /* Innenflaechen: freie Zellen, die vom Rand aus nicht erreichbar sind (4er-Nachbarschaft), liegen in einem
           * Gebaeude -> Hindernis mit der Hoehe des hoechsten Wandnachbarn der Flaeche (vereinfacht: 8 m). W696: nicht auf Karten
           * ohne Gelaende - dort ist das ummauerte Tunnelnetz die Spielflaeche (Lauf G17: 86717 Zellen gefuellt); Fels = Zelle
           * ohne Boden (lb_layers) */
            static int32_t q[BOT_OCC_MAX * BOT_OCC_MAX];
            static uint8_t vis[BOT_OCC_MAX * BOT_OCC_MAX];
            int qh = 0, qt = 0, n = s_map.ow * s_map.oh, nfill = 0;
            memset(vis, 0, (size_t)n);
            for (k = 0; k < n; k++) {
                int ci = k % s_map.ow, cj = k / s_map.ow;
                if ((ci == 0 || cj == 0 || ci == s_map.ow - 1 || cj == s_map.oh - 1) && !s_map.occ[k]) { vis[k] = 1; q[qt++] = k; }
            }
            while (qh < qt) {
                int c = q[qh++], ci = c % s_map.ow, cj = c / s_map.ow, d;
                for (d = 0; d < 4; d++) {
                    int ni = ci + (d == 0) - (d == 1), nj = cj + (d == 2) - (d == 3), nk;
                    if (ni < 0 || nj < 0 || ni >= s_map.ow || nj >= s_map.oh) continue;
                    nk = nj * s_map.ow + ni;
                    if (vis[nk] || s_map.occ[nk]) continue;
                    vis[nk] = 1;
                    q[qt++] = nk;
                }
            }
            for (k = 0; k < n; k++)
                if (!s_map.occ[k] && !vis[k]) { s_map.occ[k] = 8; nfill++; }
            sc.nfill = nfill;
        }
        if (s_map.valid & BOT_M_WATER) /* Bruecken ueber Wasser */
            for (j = 0; j < s_map.oh; j++)
                for (i = 0; i < s_map.ow; i++) {
                    double x = x0 + (i + 0.5) * s_map.o_cell, z = z0 + (j + 0.5) * s_map.o_cell, g = lb_ground_game(x, z);
                    float a[3], b[3];
                    if (g >= s_map.water_level) continue;
                    a[0] = b[0] = (float)(x * 100.0);
                    a[2] = b[2] = (float)(z * 100.0);
                    a[1] = (float)((s_map.water_level + 60.0) * 100.0);
                    b[1] = (float)((g - 5.0) * 100.0);
                    sc.nray++;
                    if (loc_ray_cast(a, b, 0, 0x80000000u, sc.ign, 0x1200)) {
                        u32 o = rd32(LB_RAY_OBJ) & 0xFFFFu;
                        double y = rdf(LB_RAY_REC + 4u) / 100.0;
                        int fl = o != 0x7FFFu ? (int)rd32(rd32(LB_OBJT) + o * 0x60u + 0x2Cu) : 0;
                        if (o != 0x7FFFu && !(fl & 0x400) && rdf(LB_RAY_NY) > 0.9f && y >= s_map.water_level - 1.0 &&
                            y <= s_map.water_level + 30.0)
                            s_map.occ[j * s_map.ow + i] = BOT_OCC_DECK;
                    }
                }
        for (k = 0; k < s_map.ow * s_map.oh; k++) {
            if (s_map.occ[k] == BOT_OCC_DECK) ndeck++;
            else if (s_map.occ[k]) nobj++;
        }
        s_map.valid |= BOT_M_OCC;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        s_map.valid &= ~BOT_M_OCC;
    }
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&fq);
    HLOG_I("LOCBOT: Abtastung %s %dx%d Zellen je %.1f m, Strahlen %d (Treffer %d, VT/frei %d, innen %d), Hindernis %.2f %%, Bruecke %.2f %%, %.0f ms",
           (s_map.valid & BOT_M_OCC) ? "ok" : "FEHLER", s_map.ow, s_map.oh, s_map.o_cell, sc.nray, sc.nhit, sc.nskip, sc.nfill,
           100.0 * nobj / (double)(s_map.ow * s_map.oh), 100.0 * ndeck / (double)(s_map.ow * s_map.oh),
           (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)(fq.QuadPart ? fq.QuadPart : 1));
}

static void lb_occ_dump(void) /* DIAG (W663, nur Labor): Hindernisraster als PGM (W698: nach lb_layers) */
{
    int i, j;
    double x0 = s_map.o_x0, z0 = s_map.o_z0;
    if (g_cfg.loc_bots_diag && (s_map.valid & BOT_M_OCC) && g_cfg.loc_bots_scan_dump[0]) { /* DIAG: Raster als PGM (nur Labor) */
        FILE *fp = NULL;
        if (fopen_s(&fp, g_cfg.loc_bots_scan_dump, "wb") == 0 && fp) {
            fprintf(fp, "P5\n%d %d\n255\n", s_map.ow, s_map.oh);
            for (j = s_map.oh - 1; j >= 0; j--)
                for (i = 0; i < s_map.ow; i++) {
                    int v = s_map.occ[j * s_map.ow + i];
                    double g = lb_ground_game(x0 + (i + 0.5) * s_map.o_cell, z0 + (j + 0.5) * s_map.o_cell);
                    int bg = (s_map.valid & BOT_M_WATER) && g < s_map.water_level ? 30 : 0;
                    fputc(v == 0 ? bg : v == BOT_OCC_DECK ? 90 : (v * 4 + 100 > 255 ? 255 : v * 4 + 100), fp);
                }
            fclose(fp);
        }
    }
}

/* W696: Hoehenraster der Karten ohne Gelaende aus senkrechten Strahlen (wie das Spiel selbst den Boden objektbasiert holt,
 * FUN_000305C0: Flags 0x1200). Je Rasterpunkt (Gitter des Spielrasters, 50 m) alle nach oben weisenden Flaechen (ny > 0,7)
 * von oben nach unten, hoechstens LB_GR_LAY (Hoehlenkarten koennen Decken/Ebenen haben). Ebene nach Zusammenhang:
 * Flutfuellung ab den VT-Plaetzen (Flaeche unter dem VT), der Nachbarpunkt nimmt die Flaeche mit dem kleinsten Hoehensprung
 * (<= LB_GR_STEP); nicht erreichte Punkte die oberste Flaeche; Punkte ohne Flaeche bekommen die Nachbarhoehe und werden nach
 * der Abtastung im Hindernisraster gesperrt (lb_layers). Deterministisch: nur statische Geometrie, feste Reihenfolge,
 * zur ersten Bot-Entnahme (auf allen Clients derselbe Spieltick). */
#define LB_GR_LAY 4
#define LB_GR_TOP 400.0  /* m, ueber aller Geometrie der Karten 04/14/16 (Objekte y 0..100 m) */
#define LB_GR_BOT -50.0
#define LB_GR_STEP 30.0  /* m Hoehensprung je 50-m-Schritt (Steigung 0,6) */
#define LB_GR_REC 0x57BA28u /* Ergebnissatz Klasse 0x40000000 (Boden des Spiels: FUN_000305C0 liest y = [0x57BA2C]) */
static float s_gr_lay[BOT_HMAX * BOT_HMAX][LB_GR_LAY];
static uint8_t s_gr_nl[BOT_HMAX * BOT_HMAX];

/* Nach oben weisende Flaechen (ny > 0,7) im senkrechten Strahl bei (x, z), von oben nach unten, hoechstens LB_GR_LAY;
 * VTs und Flag-0x400-Objekte werden durchstossen. Strahl wie der Boden des Spiels (FUN_000305C0): Klasse 0x40000000, 0x1200. */
static int lb_floor_col(lb_scan_t *sc, double x, double z, float *lay, int nmax)
{
    double y = LB_GR_TOP;
    int nl = 0, guard = 0;
    while (nl < nmax && guard++ < 3 * nmax) {
        float a[3], b[3];
        u32 o;
        double hy;
        int skip = 0;
        a[0] = b[0] = (float)(x * 100.0);
        a[2] = b[2] = (float)(z * 100.0);
        a[1] = (float)(y * 100.0);
        b[1] = (float)(LB_GR_BOT * 100.0);
        sc->nray++;
        if (!loc_ray_cast(a, b, 0, 0x40000000u, sc->ign, 0x1200)) break;
        o = rd32(LB_GR_REC + 0x60u) & 0xFFFFu;
        hy = rdf(LB_GR_REC + 4u) / 100.0;
        if (hy > y - 0.01) { y -= 0.5; continue; } /* kein Fortschritt (Treffer am Startpunkt) */
        if (o != 0x7FFFu) {
            int m;
            for (m = 0; m < sc->nvt; m++)
                if (sc->vtobj[m] == (int)o) skip = 1;
            if ((int)rd32(rd32(LB_OBJT) + o * 0x60u + 0x2Cu) & 0x400) skip = 1;
        }
        if (!skip && rdf(LB_GR_REC + 0x54u) > 0.7f) lay[nl++] = (float)hy;
        y = hy - 0.5;
    }
    return nl;
}

static void lb_ground_rays(int hw, int hh)
{
    static int32_t q[BOT_HMAX * BOT_HMAX];
    static uint8_t got[BOT_HMAX * BOT_HMAX];
    lb_scan_t sc;
    int i, j, k, n = hw * hh, qh = 0, qt = 0, nreach = 0, nseed = 0, cnt[LB_GR_LAY + 1];
    LARGE_INTEGER t0, t1, fq;
    QueryPerformanceCounter(&t0);
    lb_scan_vts(&sc);
    memset(cnt, 0, sizeof cnt);
    memset(got, 0, (size_t)n);
    for (j = 0; j < hh; j++)
        for (i = 0; i < hw; i++) {
            int nl;
            k = j * hw + i;
            nl = lb_floor_col(&sc, i * 50.0, j * 50.0, s_gr_lay[k], LB_GR_LAY);
            s_gr_nl[k] = (uint8_t)nl;
            cnt[nl]++;
            s_map.height[k] = nl ? s_gr_lay[k][0] : 0.0f;
        }
    for (k = 0; k < 10 + BOT_MAX_GOALS; k++) { /* Saat: Flaeche unter jedem VT und jeder Basis (VTs stehen bei der
                                                * ersten Entnahme evtl. noch auf dem Platzhalter (2000, 0, 2000), ausserhalb der Zone) */
        u32 o = k < 10 ? rd32(lb_vt(k) + 0xCu) : (k - 10 < (int)rd32(LB_NBASE) ? rd32(LB_BASE0 + (u32)(k - 10) * 0x4Cu + 0x48u) : 0u);
        double vx, vy, vz;
        int ci, cj, c, m, best = -1;
        if (!o) continue;
        vx = rdf(o + 0xCu) / 100.0; vy = rdf(o + 0x10u) / 100.0; vz = rdf(o + 0x14u) / 100.0;
        ci = (int)(vx / 50.0 + 0.5); cj = (int)(vz / 50.0 + 0.5);
        if (ci < 0 || cj < 0 || ci >= hw || cj >= hh) continue;
        c = cj * hw + ci;
        for (m = 0; m < s_gr_nl[c]; m++)
            if (s_gr_lay[c][m] <= vy + 5.0 && (best < 0 || s_gr_lay[c][m] > s_gr_lay[c][best])) best = m;
        if (best < 0 || got[c]) continue;
        s_map.height[c] = s_gr_lay[c][best];
        got[c] = 1;
        q[qt++] = c;
        nseed++;
    }
    while (qh < qt) {
        int c = q[qh++], ci = c % hw, cj = c / hw, d;
        nreach++;
        for (d = 0; d < 4; d++) {
            int ni = ci + (d == 0) - (d == 1), nj = cj + (d == 2) - (d == 3), nk, m, best = -1;
            double bd = LB_GR_STEP;
            if (ni < 0 || nj < 0 || ni >= hw || nj >= hh) continue;
            nk = nj * hw + ni;
            if (got[nk]) continue;
            for (m = 0; m < s_gr_nl[nk]; m++) {
                double dh = fabs(s_gr_lay[nk][m] - s_map.height[c]);
                if (dh <= bd) { bd = dh; best = m; }
            }
            if (best < 0) continue;
            s_map.height[nk] = s_gr_lay[nk][best];
            got[nk] = 1;
            q[qt++] = nk;
        }
    }
    /* Punkte ohne Flaeche: Hoehe des Nachbarn (Ausbreitung ab allen Punkten mit Flaeche), gesperrt in lb_layers */
    qh = qt = 0;
    for (k = 0; k < n; k++) {
        got[k] = s_gr_nl[k] > 0;
        if (got[k]) q[qt++] = k;
    }
    while (qh < qt) {
        int c = q[qh++], ci = c % hw, cj = c / hw, d;
        for (d = 0; d < 4; d++) {
            int ni = ci + (d == 0) - (d == 1), nj = cj + (d == 2) - (d == 3), nk;
            if (ni < 0 || nj < 0 || ni >= hw || nj >= hh) continue;
            nk = nj * hw + ni;
            if (got[nk]) continue;
            s_map.height[nk] = s_map.height[c];
            got[nk] = 1;
            q[qt++] = nk;
        }
    }
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&fq);
    HLOG_I("LOCBOT: Gelaende aus Strahlen (Karte ohne Raster) %dx%d Punkte, Flaechen 0/1/2/3/4: %d/%d/%d/%d/%d, Saat %d, "
           "zusammenhaengend %d, Strahlen %d, %.0f ms", hw, hh, cnt[0], cnt[1], cnt[2], cnt[3], cnt[4], nseed, nreach, sc.nray,
           (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)(fq.QuadPart ? fq.QuadPart : 1));
}

/* W698 Ebenen der Karten ohne Gelaende (ersetzt W696 lb_ground_block "Zellen ohne Boden sperren"). Beleg Saeulen-Abzug (lb_col_dump):
 * Mission 11 hat Boeden auf 50 m und 100 m, Rampen dazwischen und ~3600 Zellen mit zwei Boeden (Galerie/Bruecke ueber Halle); das
 * 50-m-Hoehenraster kennt je Punkt nur einen, die waagrechten Abtaststrahlen (5 m ueber diesem Boden) liefen auf der anderen Ebene durch
 * Boden bzw. Luft, Rampen erschienen als Wand. Jetzt je 10-m-Zelle:
 *  1) alle nach oben weisenden Flaechen im senkrechten Strahl (bis LB_LY_MAX, oben -> unten, naeher als 3 m zusammengefasst);
 *  2) erreichbar: Flutfuellung ueber Zelle x Boden ab den Flaechen unter VTs und Basen, Nachbar (4er) mit Hoehensprung <= BOT_LAY_STEP
 *     (Rampen ~3,5 m je 10 m); nicht erreichbare Boeden (Kistendeckel, Wandkronen, geschlossene Raeume) zaehlen nicht;
 *  3) Lagen: unterster und oberster erreichbarer Boden -> onl/ofh (Schritt 1 m ab LB_GR_BOT); Zelle ohne erreichbaren Boden = Fels (40);
 *  4) Waende je Lage: waagrechter Strahl von Zellmitte zu Zellmitte der 4 Nachbarn, je 5 m ueber dem eigenen bzw. dem stetig
 *     anschliessenden Boden; Treffer sperrt die getroffene Zelle in ihrer Lage (occ bzw. occ1). Absaetze sperrt der Feinplaner selbst.
 * Deterministisch: statische Geometrie, feste Reihenfolge, zur ersten Bot-Entnahme. */
#define LB_LY_MAX 8
#define LB_LY_DEDUP 3.0
static uint8_t s_ly_f[BOT_OCC_MAX * BOT_OCC_MAX][LB_LY_MAX]; /* Boeden (m ueber LB_GR_BOT), oben -> unten */
static uint8_t s_ly_n[BOT_OCC_MAX * BOT_OCC_MAX];
static uint8_t s_ly_r[BOT_OCC_MAX * BOT_OCC_MAX];           /* Bitmaske erreichbarer Boeden */

static int lb_ly_match(int n, double h) /* Boden der Zelle n, der an Hoehe h (m ueber LB_GR_BOT) stetig anschliesst, -1 = keiner */
{
    int q, b = -1;
    double bd = BOT_LAY_STEP;
    for (q = 0; q < s_ly_n[n]; q++) {
        double d = fabs((double)s_ly_f[n][q] - h);
        if (d <= bd) { bd = d; b = q; }
    }
    return b;
}

static void lb_layers(void)
{
    static int32_t q[BOT_OCC_MAX * BOT_OCC_MAX];
    lb_scan_t sc;
    int w = s_map.ow, h = s_map.oh, n = w * h, k, qh = 0, qt = 0, nseed = 0, nfloor = 0, nreach = 0, n2 = 0, nrock = 0, nwall = 0, full = 0;
    LARGE_INTEGER t0, t1, fq;
    if (!s_gnd_ray || !(s_map.valid & BOT_M_OCC)) return;
    QueryPerformanceCounter(&t0);
    lb_scan_vts(&sc);
    memset(s_ly_n, 0, (size_t)n);
    memset(s_ly_r, 0, (size_t)n);
    __try {
        for (k = 0; k < n; k++) { /* 1) Flaechen je Zelle */
            float lay[LB_LY_MAX];
            int nl = lb_floor_col(&sc, s_map.o_x0 + (k % w + 0.5) * s_map.o_cell, s_map.o_z0 + (k / w + 0.5) * s_map.o_cell, lay, LB_LY_MAX), m;
            for (m = 0; m < nl; m++) {
                double v = floor(lay[m] - LB_GR_BOT + 0.5);
                if (v < 0.0 || v > 255.0) continue;
                if (s_ly_n[k] && s_ly_f[k][s_ly_n[k] - 1] - v < LB_LY_DEDUP) continue;
                s_ly_f[k][s_ly_n[k]++] = (uint8_t)v;
                nfloor++;
            }
        }
        for (k = 0; k < 10 + BOT_MAX_GOALS; k++) { /* 2) Saat: Flaeche unter VT/Basis (hoechste bis 5 m ueber dem Objekt) */
            u32 o = k < 10 ? rd32(lb_vt(k) + 0xCu) : (k - 10 < (int)rd32(LB_NBASE) ? rd32(LB_BASE0 + (u32)(k - 10) * 0x4Cu + 0x48u) : 0u);
            double vx, vy, vz;
            int ci, cj, c, m, best = -1;
            if (!o) continue;
            vx = rdf(o + 0xCu) / 100.0; vy = rdf(o + 0x10u) / 100.0 - LB_GR_BOT; vz = rdf(o + 0x14u) / 100.0;
            ci = (int)floor((vx - s_map.o_x0) / s_map.o_cell); cj = (int)floor((vz - s_map.o_z0) / s_map.o_cell);
            if (ci < 0 || cj < 0 || ci >= w || cj >= h) continue;
            c = cj * w + ci;
            for (m = 0; m < s_ly_n[c]; m++)
                if (s_ly_f[c][m] <= vy + 5.0) { best = m; break; } /* oben -> unten: erster passender ist der hoechste */
            if (best < 0 || (s_ly_r[c] & (1u << best))) continue;
            s_ly_r[c] |= (uint8_t)(1u << best);
            q[qt++] = c * LB_LY_MAX + best;
            nseed++;
        }
        while (qh < qt) {
            int c = q[qh] / LB_LY_MAX, l = q[qh] % LB_LY_MAX, ci = c % w, cj = c / w, d, m;
            qh++;
            for (d = 0; d < 4; d++) {
                int ni = ci + (d == 0) - (d == 1), nj = cj + (d == 2) - (d == 3), nk;
                if (ni < 0 || nj < 0 || ni >= w || nj >= h) continue;
                nk = nj * w + ni;
                for (m = 0; m < s_ly_n[nk]; m++) {
                    if ((s_ly_r[nk] & (1u << m)) || fabs((double)s_ly_f[nk][m] - s_ly_f[c][l]) > BOT_LAY_STEP) continue;
                    if (qt >= n) { full = 1; continue; }
                    s_ly_r[nk] |= (uint8_t)(1u << m);
                    q[qt++] = nk * LB_LY_MAX + m;
                }
            }
        }
        if (!nseed) /* keine Saat (VTs noch auf dem Platzhalter, keine Basen): alle Boeden zaehlen */
            for (k = 0; k < n; k++) s_ly_r[k] = (uint8_t)((1u << s_ly_n[k]) - 1u);
        /* 3) Lagen */
        s_map.ofh_y0 = LB_GR_BOT;
        for (k = 0; k < n; k++) {
            int m, lo = -1, hi = -1;
            for (m = 0; m < s_ly_n[k]; m++)
                if (s_ly_r[k] & (1u << m)) { if (hi < 0) hi = m; lo = m; }
            s_map.occ1[k] = 0;
            if (lo < 0) { s_map.onl[k] = 0; s_map.occ[k] = 40; s_map.occ1[k] = 40; nrock++; continue; }
            nreach++;
            s_map.occ[k] = 0;
            s_map.ofh[0][k] = s_ly_f[k][lo];
            s_map.ofh[1][k] = s_ly_f[k][hi];
            s_map.onl[k] = (uint8_t)(lo != hi ? 2 : 1);
            if (lo != hi) n2++;
        }
        /* 4) Waende je Lage */
        for (k = 0; k < n; k++) {
            int l, d;
            for (l = 0; l < s_map.onl[k]; l++) {
                double fh = s_map.ofh[l][k];
                for (d = 0; d < 4; d++) {
                    int ni = k % w + (d == 0) - (d == 1), nj = k / w + (d == 2) - (d == 3), nk, nl, hl, hk, hi2, hj2;
                    double ax, az, bx, bz, hx, hz;
                    if (ni < 0 || nj < 0 || ni >= w || nj >= h) continue;
                    nk = nj * w + ni;
                    if (!s_map.onl[nk]) continue;
                    nl = fabs((double)s_map.ofh[0][nk] - fh) <= BOT_LAY_STEP ? 0 : -1;
                    if (s_map.onl[nk] > 1 && fabs((double)s_map.ofh[1][nk] - fh) <= BOT_LAY_STEP &&
                        (nl < 0 || fabs((double)s_map.ofh[1][nk] - fh) < fabs((double)s_map.ofh[0][nk] - fh))) nl = 1;
                    if (nl < 0) continue; /* Absatz: sperrt der Feinplaner */
                    ax = s_map.o_x0 + (k % w + 0.5) * s_map.o_cell; az = s_map.o_z0 + (k / w + 0.5) * s_map.o_cell;
                    bx = s_map.o_x0 + (ni + 0.5) * s_map.o_cell; bz = s_map.o_z0 + (nj + 0.5) * s_map.o_cell;
                    if (lb_hray(&sc, ax, fh + LB_GR_BOT + LB_SCAN_H, az, bx, s_map.ofh[nl][nk] + LB_GR_BOT + LB_SCAN_H, bz, &hx, &hz) != 1) continue;
                    /* getroffene Zelle: Trefferpunkt 0,5 m in Strahlrichtung (die Flaeche liegt vor dem Hindernis) */
                    hi2 = (int)floor((hx + (bx - ax) * 0.05 - s_map.o_x0) / s_map.o_cell);
                    hj2 = (int)floor((hz + (bz - az) * 0.05 - s_map.o_z0) / s_map.o_cell);
                    hk = hi2 == ni && hj2 == nj ? nk : k;
                    hl = hk == nk ? nl : l;
                    if (hl) { if (s_map.occ1[hk] < 20) { s_map.occ1[hk] = 20; nwall++; } }
                    else if (s_map.occ[hk] < 20) { s_map.occ[hk] = 20; nwall++; }
                }
            }
        }
        s_map.valid |= BOT_M_LAYERS;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        s_map.valid &= ~(BOT_M_LAYERS | BOT_M_OCC);
    }
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&fq);
    HLOG_I("LOCBOT: Ebenen %s: Boeden %d, Saat %d, Zellen erreichbar %d (zwei Lagen %d), Fels %d, Wandzellen %d, Strahlen %d%s, %.0f ms",
           (s_map.valid & BOT_M_LAYERS) ? "ok" : "FEHLER", nfloor, nseed, nreach, n2, nrock, nwall, sc.nray, full ? ", Warteschlange voll" : "",
           (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)(fq.QuadPart ? fq.QuadPart : 1));
}

/* W698 DIAG (nur Labor, loc_bots_scan_dump): alle Flaechen je 10-m-Zelle im senkrechten Strahl (Hoehe, ny; VT/0x400 mit ny 9)
 * als Binaerdatei <dump>.col - Kopf int32 ow, oh, float o_cell, x0, z0; je Zelle uint8 n, n x (float y, float ny). */
static void lb_col_dump(void)
{
    char path[300];
    FILE *fp = NULL;
    lb_scan_t sc;
    int i, j, nall = 0;
    if (!g_cfg.loc_bots_diag || !g_cfg.loc_bots_scan_dump[0] || !(s_map.valid & BOT_M_OCC)) return;
    _snprintf_s(path, sizeof path, _TRUNCATE, "%s.col", g_cfg.loc_bots_scan_dump);
    if (fopen_s(&fp, path, "wb") != 0 || !fp) return;
    lb_scan_vts(&sc);
    {
        int32_t hd[2] = { s_map.ow, s_map.oh };
        float hf[3] = { (float)s_map.o_cell, (float)s_map.o_x0, (float)s_map.o_z0 };
        fwrite(hd, sizeof hd, 1, fp);
        fwrite(hf, sizeof hf, 1, fp);
    }
    __try {
        for (j = 0; j < s_map.oh; j++)
            for (i = 0; i < s_map.ow; i++) {
                double x = s_map.o_x0 + (i + 0.5) * s_map.o_cell, z = s_map.o_z0 + (j + 0.5) * s_map.o_cell, y = LB_GR_TOP;
                float rec[16][2];
                uint8_t n = 0;
                int guard = 0;
                while (n < 16 && guard++ < 40) {
                    float a[3], b[3];
                    u32 o;
                    double hy;
                    a[0] = b[0] = (float)(x * 100.0);
                    a[2] = b[2] = (float)(z * 100.0);
                    a[1] = (float)(y * 100.0);
                    b[1] = (float)(LB_GR_BOT * 100.0);
                    sc.nray++;
                    if (!loc_ray_cast(a, b, 0, 0x40000000u, sc.ign, 0x1200)) break;
                    o = rd32(LB_GR_REC + 0x60u) & 0xFFFFu;
                    hy = rdf(LB_GR_REC + 4u) / 100.0;
                    if (hy > y - 0.01) { y -= 0.5; continue; }
                    rec[n][0] = (float)hy;
                    rec[n][1] = rdf(LB_GR_REC + 0x54u);
                    if (o != 0x7FFFu) {
                        int m;
                        for (m = 0; m < sc.nvt; m++)
                            if (sc.vtobj[m] == (int)o) rec[n][1] = 9.0f;
                        if ((int)rd32(rd32(LB_OBJT) + o * 0x60u + 0x2Cu) & 0x400) rec[n][1] = 9.0f;
                    }
                    n++;
                    y = hy - 0.5;
                }
                fwrite(&n, 1, 1, fp);
                if (n) fwrite(rec, sizeof rec[0], n, fp);
                nall += n;
            }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        nall = -1;
    }
    fclose(fp);
    HLOG_I("LOCBOT-DIAG: Saeulen-Abzug %s: %d Flaechen, Strahlen %d", path, nall, sc.nray);
}

/* W698 DIAG (nur Labor, loc_bots_probe "x0,z0,x1,z1,y"): waagrechter Strahl wie lb_hray (Hindernis-Klasse), Ergebnis mit Objekt und
 * Flags - zeigt, ob eine Tuer/ein Tor im Lauf der Mission aufgeht (Karte 14: Startraum Seite 0, Ausgang Ost). */
static void lb_probe(u32 k)
{
    double p[5], hx = 0.0, hz = 0.0;
    float a[3], b[3];
    lb_scan_t sc;
    int hit = 0, o = -1, fl = 0;
    if (!g_cfg.loc_bots_diag || !g_cfg.loc_bots_probe[0] ||
        sscanf_s(g_cfg.loc_bots_probe, "%lf,%lf,%lf,%lf,%lf", &p[0], &p[1], &p[2], &p[3], &p[4]) != 5)
        return;
    lb_scan_vts(&sc);
    a[0] = (float)(p[0] * 100.0); a[1] = (float)(p[4] * 100.0); a[2] = (float)(p[1] * 100.0);
    b[0] = (float)(p[2] * 100.0); b[1] = (float)(p[4] * 100.0); b[2] = (float)(p[3] * 100.0);
    __try {
        hit = loc_ray_cast(a, b, 0, 0x80000000u, sc.ign, 0) ? 1 : 0;
        if (hit) {
            o = (int)(rd32(LB_RAY_OBJ) & 0xFFFFu);
            hx = rdf(LB_RAY_REC) / 100.0;
            hz = rdf(LB_RAY_REC + 8u) / 100.0;
            if (o != 0x7FFF) fl = (int)rd32(rd32(LB_OBJT) + (u32)o * 0x60u + 0x2Cu);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        hit = -1;
    }
    HLOG_I("LOCBOT-DIAG: Sonde k=%u Treffer=%d Objekt=%d Flags=0x%X bei (%.1f,%.1f)", k, hit, o, fl, hx, hz);
}

/* ================= Karte (einmal je Mission, bei der ersten Bot-Entnahme) ================= */
static void lb_map_init(void)
{
    u32 hg = rd32(LB_HGT), gw = rd32(LB_GW), gh = rd32(LB_GH);
    int i, j, step = 1, hw, hh, rc;
    u32 nb;
    /* Tabellen sind schon gefuellt (lb_prepare); Gelaende jetzt (erst in der Mission geladen) */
    s_map.valid &= BOT_M_WEAPONS | BOT_M_VTS | BOT_M_VMODEL;
    s_gnd_ray = 0;
    if (hg && gw >= 2u && gh >= 2u && gw <= 1024u && gh <= 1024u) {
        while ((int)((gw + (u32)step - 1u) / (u32)step) > BOT_HMAX || (int)((gh + (u32)step - 1u) / (u32)step) > BOT_HMAX) step++;
        hw = (int)((gw - 1u) / (u32)step) + 1;
        hh = (int)((gh - 1u) / (u32)step) + 1;
        s_map.hw = hw;
        s_map.hh = hh;
        s_map.h_cell = 50.0 * step;
        s_map.h_x0 = s_map.h_z0 = 0.0;
        __try {
            if (!rd32(LB_GND_ON) && step == 1) { /* W696: Karte ohne Gelaende (Raster leer) -> Boden aus Strahlen */
                lb_ground_rays(hw, hh);
                s_gnd_ray = 1;
            } else {
                const float *h = (const float *)(uintptr_t)hg;
                for (j = 0; j < hh; j++)
                    for (i = 0; i < hw; i++) s_map.height[j * hw + i] = h[(u32)(j * step) * gw + (u32)(i * step)] / 100.0f;
            }
            s_map.valid |= BOT_M_HEIGHT;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            s_gnd_ray = 0;
            s_map.valid &= ~BOT_M_HEIGHT;
        }
    }
    if (rd32(LB_WATER_ON)) {
        s_map.water_level = rdf(LB_WATER) / 100.0;
        s_map.valid |= BOT_M_WATER;
    }
    if (gw >= 2u && gh >= 2u) {
        double mg = (double)(int)rd32(LB_ZONE) / 100.0, xm = (gw - 1u) * 50.0, zm = (gh - 1u) * 50.0;
        if (mg < 0.0 || mg * 2.0 >= xm) mg = 0.0;
        s_map.zone_x0 = mg;
        s_map.zone_z0 = mg;
        s_map.zone_x1 = (double)gw * 50.0 - mg;
        s_map.zone_z1 = (double)gh * 50.0 - mg;
        if (s_map.zone_x1 > xm) s_map.zone_x1 = xm;
        if (s_map.zone_z1 > zm) s_map.zone_z1 = zm;
        s_map.valid |= BOT_M_ZONE;
    }
    s_map.n_buildings = 0; /* Gebaeude: Hindernisraster aus der Kollision (W663, lb_scan), sonst Sonde + Lernraster */
    loc_ray_selftest_run(); /* W724 DIAG (loc_ray_selftest), Standard aus */
    lb_scan();
    lb_layers(); /* W698: Karten ohne Gelaende */
    lb_occ_dump();
    if (s_gnd_ray) lb_col_dump(); /* W698 DIAG */
    s_map.ford_in = g_cfg.loc_bots_ford_cm > 0 ? g_cfg.loc_bots_ford_cm / 100.0 : 0.0; /* DIAG Labor */
    s_map.climb_in = g_cfg.loc_bots_climb_pct > 0 ? g_cfg.loc_bots_climb_pct / 100.0 : 0.0;
    s_map.n_goals = 0;
    nb = rd32(LB_NBASE);
    /* W696: vorher bei mehr als BOT_MAX_GOALS (8) Basen gar keine Ziele (Missionen 5/11/16: Karten 20/14/02 mit 11/12/9 Basen) */
    if (nb > BOT_MAX_GOALS) HLOG_I("LOCBOT: %u Basen, nur die ersten %d als Ziel", nb, BOT_MAX_GOALS);
    if (s_lb.mode == 0 && nb > 0u) {
        for (i = 0; i < (int)nb && s_map.n_goals < BOT_MAX_GOALS; i++) {
            u32 o = rd32(LB_BASE0 + (u32)i * 0x4Cu + 0x48u);
            if (!o) continue;
            s_map.goal[s_map.n_goals].x = rdf(o + 0xCu) / 100.0;
            s_map.goal[s_map.n_goals].y = rdf(o + 0x10u) / 100.0;
            s_map.goal[s_map.n_goals].z = rdf(o + 0x14u) / 100.0;
            s_map.goal_kind[s_map.n_goals] = BOT_GOAL_BASE;
            s_map.goal_side[s_map.n_goals] = -1;
            s_map.n_goals++;
        }
    }
    if (s_map.n_goals) s_map.valid |= BOT_M_GOALS;
    for (i = 0; g_cfg.loc_bots_diag && i < (int)nb && i < BOT_MAX_GOALS; i++) /* DIAG: Basen (Besitzer +0/+4, Position) */
        HLOG_I("LOCBOT-DIAG: Basis %d +0=%d +4=%d +8=%.0f +0x34=%d pos=(%.0f,%.0f)", i, (int)rd32(LB_BASE0 + (u32)i * 0x4Cu),
               (int)rd32(LB_BASE0 + (u32)i * 0x4Cu + 4u), (double)rdf(LB_BASE0 + (u32)i * 0x4Cu + 8u),
               (int)rd32(LB_BASE0 + (u32)i * 0x4Cu + 0x34u), i < s_map.n_goals ? s_map.goal[i].x : -1.0,
               i < s_map.n_goals ? s_map.goal[i].z : -1.0);
    if (s_map.valid & BOT_M_HEIGHT) { /* W663: Gelaende der Karte (Anteile der Rasterpunkte in der Zone; nur Zahlen) */
        int nz = 0, nw = 0, nd = 0, s25 = 0, s40 = 0, s55 = 0;
        for (j = 0; j < s_map.hh; j++)
            for (i = 0; i < s_map.hw; i++) {
                double x = s_map.h_x0 + i * s_map.h_cell, z = s_map.h_z0 + j * s_map.h_cell, sl, dep;
                if ((s_map.valid & BOT_M_ZONE) && (x < s_map.zone_x0 || x > s_map.zone_x1 || z < s_map.zone_z0 || z > s_map.zone_z1)) continue;
                nz++;
                dep = (s_map.valid & BOT_M_WATER) ? s_map.water_level - s_map.height[j * s_map.hw + i] : -1.0;
                if (dep > 0.0) nw++;
                if (dep >= 10.2) nd++;
                sl = lb_slope_here(x, z);
                if (sl >= 0.25) s25++;
                if (sl >= 0.40) s40++;
                if (sl >= 0.55) s55++;
            }
        if (nz)
            HLOG_I("LOCBOT: Gelaende Karte Punkte %d Wasser %.1f %% (tief >= 10,2 m %.1f %%) Hang >= 0,25 %.1f %% >= 0,40 %.1f %% >= 0,55 %.1f %%",
                   nz, 100.0 * nw / nz, 100.0 * nd / nz, 100.0 * s25 / nz, 100.0 * s40 / nz, 100.0 * s55 / nz);
    }
    rc = bot_mission_init(&s_map, s_lb.seed);
    s_lb.map_ok = rc == 0;
    if (g_cfg.loc_bots_diag && rc == 0) { /* DIAG W663: Faehigkeitswerte der Waffen der Bots (nur Zahlen aus den Spieltabellen) */
        uint64_t seen = 0;
        for (i = 0; i < s_lb.n; i++)
            for (j = 0; j < 6; j++) {
                int wi = s_lb.b[i].wpn[j];
                const bot_weapon_caps *wc;
                if (wi < 0 || wi >= s_map.n_weapons || wi >= 64 || (seen >> wi & 1u)) continue;
                seen |= 1ull << wi;
                wc = &s_map.wcaps[wi];
                HLOG_I("LOCBOT-DIAG: Waffe %d Klasse %d r %.0f..%.0f r_eff %.0f v %.0f Streuung %.4f dps %.0f Schaden/Patrone %.0f "
                       "Zyklus %.2f s Kosten %.2f gelenkt %d steil %d Fernrohr %d g %.1f", wi, wc->cls, wc->r_min, wc->r_max, wc->r_eff,
                       wc->v_proj, wc->spread, wc->dps, wc->dmg_per_round, wc->cycle_s, wc->cost, wc->guided, wc->indirect, wc->needs_scope,
                       wc->gravity);
            }
    }
    for (i = 0; i < s_lb.n && s_lb.map_ok; i++) {
        lb_bot_t *b = &s_lb.b[i];
        b->inited = bot_init(&b->st, &s_map, b->slot, s_lb.mode == 1 ? -1 : b->side, bot_profile_builtin(b->prof), b->vt,
                             b->seed) == 0;
        if (g_cfg.loc_bots_ab_off && b->side == g_cfg.loc_bots_ab_side) b->st.prof.feat &= ~g_cfg.loc_bots_ab_off; /* DIAG W663: A/B im Labor */
        if (g_cfg.loc_bots_ab_on && b->side == g_cfg.loc_bots_ab_side) b->st.prof.feat |= g_cfg.loc_bots_ab_on; /* DIAG W699 */
    }
    if (s_lb.pl_on && s_lb.map_ok) {
        s_lb.pb.inited = bot_init(&s_lb.pb.st, &s_map, s_lb.pb.slot, s_lb.mode == 1 ? -1 : s_lb.pb.side,
                                  bot_profile_builtin(s_lb.pb.prof), s_lb.pb.vt, s_lb.pb.seed) == 0;
        if (g_cfg.loc_bots_ab_off && s_lb.pb.side == g_cfg.loc_bots_ab_side) s_lb.pb.st.prof.feat &= ~g_cfg.loc_bots_ab_off;
        if (g_cfg.loc_bots_ab_on && s_lb.pb.side == g_cfg.loc_bots_ab_side) s_lb.pb.st.prof.feat |= g_cfg.loc_bots_ab_on;
    }
    {
        u32 vt = lb_vt(s_lb.me), o = rd32(vt + 0xCu);
        double px = o ? rdf(o + 0xCu) / 100.0 : 0.0, py = o ? rdf(o + 0x10u) / 100.0 : 0.0, pz = o ? rdf(o + 0x14u) / 100.0 : 0.0;
        int ci = (int)(px / s_map.h_cell + 0.5), cj = (int)(pz / s_map.h_cell + 0.5);
        double hc = (s_map.valid & BOT_M_HEIGHT) && ci >= 0 && cj >= 0 && ci < s_map.hw && cj < s_map.hh ? s_map.height[cj * s_map.hw + ci] : -1.0;
        HLOG_I("LOCBOT: Karte %ux%u (Schritt %d), Wasser %s %.1f m, Zone %.0f..%.0f m, Basen %d, init %d; Spieler (%.0f, %.0f, %.0f) "
               "Raster %.1f m; Waffen %d, VT-Typen %d",
               gw, gh, step, (s_map.valid & BOT_M_WATER) ? "an" : "aus", s_map.water_level, s_map.zone_x0, s_map.zone_x1,
               s_map.n_goals, rc, px, py, pz, hc, s_map.n_weapons, s_map.n_vts);
    }
}

/* ================= Weltbild je Entnahme ================= */
static int lb_alive(int j, u32 mask)
{
    u32 vt = lb_vt(j), f98 = rd32(vt + 0x98u), o = rd32(vt + 0xCu);
    if (!(mask >> j & 1u) || !o) return 0;
    if (f98 & (LB_STATE | LB_OUT)) return 0;
    return (int)(int16_t)rd16(o) > 0; /* auch mit stehendem Motor ein Ziel (Lauf S4: Spieler ohne Start, c0 != 1) */
}

static double lb_wrap(double a)
{
    while (a > BOT_PI) a -= 2.0 * BOT_PI;
    while (a <= -BOT_PI) a += 2.0 * BOT_PI;
    return a;
}

static int lb_wslot_class(const lb_bot_t *b, int s)
{
    uint16_t w = b->st.platz == b->slot && s >= 0 && s < 6 ? b->wpn[s] : BOT_NONE;
    if (w == BOT_NONE || w >= s_map.n_weapons) return BOT_WC_NONE;
    return s_map.wcaps[w].cls;
}

/* Spur einmal je Spieltick: Geschwindigkeit aus der Ortsaenderung, Treffer/Abschuesse ueber die LP, Schuesse
 * anderer VTs ueber den Magazinstand (beobachtbares Muendungsfeuer) */
/* DIAG(W668 loc_bots_projdiag, nur Labor): Geschossliste des Spiels (LoC 1.0, FUN_000CDD90): Kopf [0x6D0CD8], naechster
 * Eintrag +0x1B4; +4 Flags (Bit 0 aktiv, 0x2000000 lenkt auf ein Ziel), +0xE Waffe, +0x24 Zielobjekt, +0x28 Ziel-VT
 * (0xFFFF keiner), +0x50 Abstand zum Ziel, +0x80 vorige / +0xB0 aktuelle Lage, +0x154 Schuetze, +0x158 Waffensatz.
 * Geburt: Eintrag als Hex (0x1C0 B); jeden 2. Tick die aktiven Eintraege (ausgewaehlte Felder). Nur lesend. */
static void lb_projdiag(u32 tick)
{
    static u32 prev[512], nprev;
    static unsigned nlog;
    u32 cur[512], ncur = 0, p = rd32(0x6D0CD8u), i, k;
    if (nlog > 80000u) return;
    { /* W727: Raketenwarnung VT+0x9C Bit 30 je Platz (Wechsel) - kommt sie nur bei Lenkwaffen? */
        static u32 s_alarm;
        u32 a = 0, j;
        for (j = 0; j < 10u; j++)
            if (rd32(LB_MASK) >> j & 1u) a |= (rd32(lb_vt((int)j) + 0x9Cu) >> 30 & 1u) << j;
        if (a != s_alarm) { HLOG_I("LOCBOT-PROJ alarm t=%u maske=%03X vorher=%03X", tick, a, s_alarm); nlog++; }
        s_alarm = a;
    }
    while (p >= 0x10000u && ncur < 512u) {
        int seen = 0;
        cur[ncur++] = p;
        for (i = 0; i < nprev && !seen; i++) seen = prev[i] == p;
        if (!seen) {
            char hx[0x1C0 / 4 * 9 + 8];
            size_t o = 0;
            for (k = 0; k < 0x1C0u; k += 4u) o += (size_t)_snprintf_s(hx + o, sizeof hx - o, _TRUNCATE, "%08X ", rd32(p + k));
            HLOG_I("LOCBOT-PROJ new t=%u p=%08X raw=%s", tick, p, hx);
            nlog++;
        } else if (tick % 2u == 0u) {
            u32 ow = rd32(p + 0x154u);
            HLOG_I("LOCBOT-PROJ act t=%u p=%08X fl=%08X w=%u k8=%u tg=%u/%u d50=%.1f b0=%.1f,%.1f,%.1f 80=%.1f,%.1f,%.1f "
                   "5c=%.2f,%.2f,%.2f a4=%.2f,%.2f,%.2f bc=%.2f,%.2f,%.2f 3c=%.2f 16c=%.1f own=%u",
                   tick, p, rd32(p + 4u), rd16(p + 0xEu), rd32(p + 8u), rd32(p + 0x24u) & 0xFFFFu, rd32(p + 0x28u) & 0xFFFFu,
                   rdf(p + 0x50u), rdf(p + 0xB0u), rdf(p + 0xB4u), rdf(p + 0xB8u), rdf(p + 0x80u), rdf(p + 0x84u), rdf(p + 0x88u),
                   rdf(p + 0x5Cu), rdf(p + 0x60u), rdf(p + 0x64u), rdf(p + 0xA4u), rdf(p + 0xA8u), rdf(p + 0xACu), rdf(p + 0xBCu),
                   rdf(p + 0xC0u), rdf(p + 0xC4u), rdf(p + 0x3Cu), rdf(p + 0x16Cu), ow ? rd16(ow + 0x92u) : 0xFFFFu);
            nlog++;
        }
        p = rd32(p + 0x1B4u);
    }
    for (i = 0; i < nprev; i++) {
        int alive = 0;
        for (k = 0; k < ncur && !alive; k++) alive = cur[k] == prev[i];
        if (!alive) { HLOG_I("LOCBOT-PROJ end t=%u p=%08X", tick, prev[i]); nlog++; }
    }
    memcpy(prev, cur, ncur * sizeof cur[0]);
    nprev = ncur;
}

/* W668: Geschossliste lesen (Reihenfolge des Spiels - auf allen Clients gleich). Nur aktive Eintraege mit plausibler Lage. */
static void lb_proj_read(void)
{
    u32 p = rd32(LB_PROJ_HEAD);
    int n = 0, guard = 0;
    while (p >= 0x10000u && n < LB_PROJ_MAX && guard++ < 512) {
        /* aktiv (Bit 0); W668: ohne kosmetische Eintraege (Flag 0x2000 bzw. Art +8 != 0, z. B. aufsteigende Teile am Schuetzen
         * - Lage mit lokalem Zufall, Zwei-Client-Lauf T9: gleicher Eintrag, andere Bahn auf beiden Clients) */
        /* W690: Art 1 = Geschoss einer NEBENWAFFE (P3M2: +0xE = Sub-ID des Schuetzen bei Art 1, Haupt-ID bei Art 0) - das sind
         * Raketen, Lenkraketen, Granaten; W668 verwarf sie als "kosmetisch", damit wich kein Bot je einer Rakete aus */
        u32 art = rd32(p + 8u);
        if ((rd32(p + 4u) & 0x2001u) == 1u && art <= 1u) {
            lb_pj_t *q = &s_lb.pj[n];
            u32 ow = rd32(p + 0x154u), tg = rd32(p + 0x28u) & 0xFFFFu, os = ow >= 0x10000u ? rd16(ow + 0x92u) : 0xFFFFu;
            double sp;
            /* Kennung: Abschusspunkt (+0x5C, fest im Flug), Schuetze und Waffe (+0xE) - NIE die Adresse des Eintrags: die Pools
             * belegen die Clients verschieden (Zwei-Client-Lauf T6: gleiche Geschosse, andere Eintraege -> Desync) */
            q->id = lb_mix(lb_mix(lb_mix(rd32(p + 0x5Cu), rd32(p + 0x60u)), rd32(p + 0x64u)), (os & 0xFFFFu) | ((u32)rd16(p + 0xEu) << 16));
            q->x = rdf(p + 0xB0u) / 100.0;
            q->y = rdf(p + 0xB4u) / 100.0;
            q->z = rdf(p + 0xB8u) / 100.0;
            q->vx = (q->x - rdf(p + 0x80u) / 100.0) / BOT_TICK_S;
            q->vy = (q->y - rdf(p + 0x84u) / 100.0) / BOT_TICK_S;
            q->vz = (q->z - rdf(p + 0x88u) / 100.0) / BOT_TICK_S;
            sp = sqrt(q->vx * q->vx + q->vy * q->vy + q->vz * q->vz);
            q->age = sp > 1.0 ? rdf(p + 0x16Cu) / 100.0 / sp : 0.0;
            q->owner = os < 10u ? (int)os : -1;
            /* W727 (#224): +0x28 = Lock-Ziel des Schuetzen beim Abschuss fuer JEDE Waffe (FUN_000CCED0: Feuerauftrag +0x26 = VT+0x37A,
             * FUN_000CADE0: Geschoss+0x28 = Auftrag+0x26) - gelenkt nur mit Flugbahntyp 3/8 (+0x10 = Waffe+0x50, wie bot_weapon_data.guided) */
            q->target = tg < 10u ? (int)tg : -1;
            q->weapon = lb_map_wid(art ? 3 : 0, rd16(p + 0xEu));
            {
                unsigned traj = rd16(p + 0x10u);
                q->guided = traj == 3u || traj == 8u;
            }
            /* nur Geschosse eines VT (Schuetze bekannt): Eintraege ohne Schuetzen sind nicht sicher auf allen Clients gleich */
            if (q->owner >= 0 && q->x == q->x && q->z == q->z && fabs(q->x) < 1e5 && fabs(q->z) < 1e5 && sp < 5000.0) n++;
        }
        p = rd32(p + 0x1B4u);
    }
    s_lb.npj = n;
}

/* DIAG W719: Zielgeometrie je VT-Typ aus dem Spielstand (nur Labor, nur Zahlen) - Hoehen ueber dem Objektursprung (= Boden, pos.y):
 * Augenknoten VT+0x39C (Strahlursprung des Lock-Kandidaten, FUN_000B8B00), Zielknoten (FUN_000B0C00: Knoten Modell-Byte +1, Lage je
 * Sicht +0x130 + Sicht * 0x40 - der Lock-Kandidat FUN_000B4C90 prueft die Kugel um diesen Punkt), Abschusspunkt der Geschosse (+0x5C,
 * erster Flug-Tick) je Haupt-/Nebenwaffe. Zielknoten nur, wenn er beim Objekt liegt (je Sicht nur fuer gezeichnete VTs gesetzt). */
typedef struct lb_geo_t { u32 n; double s, lo, hi; } lb_geo_t;
static lb_geo_t s_geo[40][4]; /* [Typ][0 Auge, 1 Zielknoten, 2 Abschuss Haupt, 3 Abschuss Neben] */
static void lb_geo_add(int t, int k, double v)
{
    lb_geo_t *g;
    if (t < 0 || t >= 40) return;
    g = &s_geo[t][k];
    if (!g->n || v < g->lo) g->lo = v;
    if (!g->n || v > g->hi) g->hi = v;
    g->n++;
    g->s += v;
}

static void lb_geodiag(void)
{
    u32 mask = rd32(LB_MASK), view = rd32(0x306A6Cu), p = rd32(LB_PROJ_HEAD);
    int j, guard = 0;
    if (view > 3u) return;
    for (j = 0; j < 10; j++) {
        u32 vt = lb_vt(j), o = rd32(vt + 0xCu), mo, nb;
        int t = (int)rd16(vt + 0x88u);
        double oy, ny, nx, nz;
        if (!(mask >> j & 1u) || !o || !lb_alive(j, mask)) continue;
        oy = rdf(o + 0x10u);
        if (fabs(oy / 100.0 - lb_ground(rdf(o + 0xCu) / 100.0, rdf(o + 0x14u) / 100.0)) > 3.0) continue; /* nur am Boden (Raster) */
        lb_geo_add(t, 0, (rdf(vt + 0x3A0u) - oy) / 100.0);
        mo = rd32(0x560BD4u) ? rd32(rd32(0x560BD4u) + (u32)rd16(o + 2u) * 4u) : 0u; /* Modelltabelle: DAT_00560BD4 ist der Zeiger darauf */
        if (!mo || rd32(o + 0x50u) < 0x10000u) continue;
        nb = rd32(o + 0x50u) + (u32)rd8(mo + 1u) * 0x1E0u + view * 0x40u + 0x130u;
        nx = rdf(nb) - rdf(o + 0xCu);
        ny = rdf(nb + 4u) - oy;
        nz = rdf(nb + 8u) - rdf(o + 0x14u);
        if (t >= 0 && t < 40 && s_geo[t][1].n == 0u && (s_geo[t][0].n % 2000u) == 1u) { /* Rohwerte, solange kein gueltiger Zielknoten */
            u32 v2, nk = rd8(mo + 1u), ne = rd8(mo + 0xBu);
            char rb[200];
            int ro = 0;
            for (v2 = 0; v2 < 4u; v2++) {
                u32 q = rd32(o + 0x50u) + nk * 0x1E0u + v2 * 0x40u + 0x130u;
                ro += _snprintf_s(rb + ro, sizeof rb - (size_t)ro, _TRUNCATE, " s%u=(%.0f,%.0f,%.0f)", v2, rdf(q) - rdf(o + 0xCu), rdf(q + 4u) - oy,
                                  rdf(q + 8u) - rdf(o + 0x14u));
            }
            HLOG_I("LOCBOT-DIAG: Georoh typ=%d sicht=%u knoten=%u auge_knoten=%u%s (cm)", t, view, nk, ne, rb);
        }
        if (nx * nx + nz * nz < 1500.0 * 1500.0 && ny > 0.0 && ny < 6000.0) lb_geo_add(t, 1, ny / 100.0);
    }
    while (p >= 0x10000u && guard++ < 512) {
        u32 art = rd32(p + 8u), ow = rd32(p + 0x154u);
        if ((rd32(p + 4u) & 0x2001u) == 1u && art <= 1u && ow >= 0x10000u) {
            u32 os = rd16(ow + 0x92u);
            double vx = rdf(p + 0xB0u) - rdf(p + 0x80u), vy = rdf(p + 0xB4u) - rdf(p + 0x84u), vz = rdf(p + 0xB8u) - rdf(p + 0x88u);
            double step = sqrt(vx * vx + vy * vy + vz * vz);
            if (os < 10u && step > 1.0 && rdf(p + 0x16Cu) <= step * 1.01) { /* erster Flug-Tick */
                u32 ov = lb_vt((int)os), oo = rd32(ov + 0xCu);
                if (oo) lb_geo_add((int)rd16(ov + 0x88u), 2 + (int)art, (rdf(p + 0x60u) - rdf(oo + 0x10u)) / 100.0);
            }
        }
        p = rd32(p + 0x1B4u);
    }
}

static void lb_geolog(void)
{
    int t, k;
    for (t = 0; t < 40; t++) {
        char ln[300];
        int o = 0;
        if (!s_geo[t][0].n) continue;
        for (k = 0; k < 4; k++) {
            const lb_geo_t *g = &s_geo[t][k];
            o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %s=%u/%.2f/%.2f/%.2f", k == 0 ? "auge" : k == 1 ? "knoten" : k == 2 ? "haupt" : "neben",
                             g->n, g->n ? g->s / g->n : 0.0, g->lo, g->hi);
        }
        HLOG_I("LOCBOT-DIAG: Geo typ=%d%s (n/mittel/min/max m ueber Ursprung)", t, ln);
    }
}

static void lb_track(u32 tick)
{
    u32 mask = rd32(LB_MASK);
    int j, s;
    if (s_lb.trk_have && tick == s_lb.trk_tick) return;
    for (j = 0; j < 10; j++) {
        lb_trk_t *t = &s_lb.trk[j];
        u32 vt = lb_vt(j), o = rd32(vt + 0xCu);
        int alive, hp;
        double x, y, z;
        if (!(mask >> j & 1u) || !o) { t->have = 0; continue; }
        x = rdf(o + 0xCu) / 100.0;
        y = rdf(o + 0x10u) / 100.0;
        z = rdf(o + 0x14u) / 100.0;
        hp = (int)(int16_t)rd16(o);
        alive = lb_alive(j, mask);
        t->fired = 0;
        t->fired_w = BOT_NONE;
        if (t->have && s_lb.trk_have && tick > t->tick && tick - t->tick < 40u) {
            double dt = (double)(tick - t->tick) * BOT_TICK_S, dx = x - t->x, dz = z - t->z;
            if (dx * dx + dz * dz < 900.0 * dt * dt) { t->vx = dx / dt; t->vz = dz / dt; }
            if (t->alive && alive && hp < t->hp) { /* Treffer: Angreifer = naechster feuernder Gegner (Spur) */
                int att = (int)(rd16(vt + 0x18Cu) & 0xFFFFu), d = t->hp - hp;
                lb_bot_t *ab = (att >= 0 && att < 10 && att != j) ? lb_find(att) : NULL;
                lb_bot_t *vb = lb_find(j);
                /* ein Treffer = LP-Verlust nach mindestens 4 Ticks Pause oder von einem anderen Angreifer (Brand-/Dauerschaden
                 * und Salven zaehlen nicht je Tick); Schaden zaehlt immer */
                int fresh = !(t->drop_att == att && tick - t->drop_tick <= 4u);
                t->drop_att = att;
                t->drop_tick = tick;
                if (ab && !fresh) {
                    ab->kpi.dmg += (u32)d;
                    if (j == s_lb.me) s_lb.player_dmg += (u32)d;
                    if (vb) vb->kpi.dmg_taken += (u32)d;
                } else if (ab) {
                    double tx = x - s_lb.trk[att].x, tz = z - s_lb.trk[att].z, nose = rdf(o + 0x1Cu);
                    double ang = fabs(lb_wrap(bot_atan2(-tx, -tz) - nose)); /* Peilung Ziel->Schuetze gegen Nase */
                    ab->kpi.hits++;
                    ab->kpi.hits_lk[ab->last_shot_lock & 1]++;
                    ab->kpi.hits_fss[ab->last_shot_fss & 1]++;
                    ab->kpi.dmg += (u32)d;
                    { double dd = sqrt(tx * tx + tz * tz); ab->kpi.band_hits[dd < 200.0 ? 0 : dd < 400.0 ? 1 : dd < 700.0 ? 2 : 3]++; }
                    if (ang > 2.0) ab->kpi.hits_rear++;
                    if (ab->last_fired_slot >= 0) ab->kpi.cls_hits[lb_wslot_class(ab, ab->last_fired_slot)]++;
                    if (j == s_lb.me) { s_lb.player_hits++; s_lb.player_dmg += (u32)d; }
                }
                if (vb && (fresh || !ab)) { vb->kpi.hits_taken += fresh ? 1u : 0u; vb->kpi.dmg_taken += (u32)d; }
                if (vb && fresh && vb->kpi.alive_ticks) { /* W702: Lage des Getroffenen im letzten Tick */
                    int z;
                    for (z = 0; z < LB_SX_DIMS; z++) vb->kpi.sx_h[vb->kpi.sx_cur[z]]++;
                    vb->kpi.sx_h[LB_SX_ATT + (vb->st.target == att)]++;
                }
            }
            if (t->alive && !alive && (hp <= 0 || (rd32(vt + 0x98u) & LB_OUT))) { /* Abschuss */
                int att = (int)(rd16(vt + 0x18Cu) & 0xFFFFu);
                lb_bot_t *ab = (att >= 0 && att < 10 && att != j) ? lb_find(att) : NULL, *vb = lb_find(j);
                if (ab) ab->kpi.kills++;
                if (vb) vb->kpi.deaths++;
                if (j == s_lb.me) s_lb.player_deaths++;
            }
            for (s = 0; s < 6; s++) {
                int m = (int)rd16(vt + 0x2CCu + 2u * (u32)s);
                if (m < t->mag[s] && t->mag[s] - m < 50) {
                    t->fired = 1;
                    t->fired_w = lb_map_wid(s, rd16(vt + 0xE8u + 2u * (u32)s));
                }
            }
        }
        for (s = 0; s < 6; s++) t->mag[s] = (int)rd16(vt + 0x2CCu + 2u * (u32)s);
        t->x = x; t->y = y; t->z = z; t->hp = hp; t->alive = alive; t->tick = tick; t->have = 1;
    }
    s_lb.trk_tick = tick;
    s_lb.trk_have = 1;
    lb_proj_read();
    if (g_cfg.loc_bots_projdiag) lb_projdiag(tick);
    if (g_cfg.loc_bots_diag) lb_geodiag();
}

static void lb_cockpit(int slot, bot_cockpit *ck)
{
    u32 cp = lb_cp(slot), sa = rd32(cp + 0x220u);
    int k;
    ck->stage_req = (int)rd32(cp + 0x10u);
    ck->stage = (int)rd32(cp + 0x14u);
    for (k = 0; k < 5; k++) { /* Automat cp+0x220: 0 Anfang (Schalter noch nicht), 1 laeuft, 2 fertig */
        u32 v = rd32(cp + 0x224u + 4u * (u32)k);
        if (sa == 2u) ck->sw[k] = BOT_SW_UP;
        else if (sa != 1u) ck->sw[k] = BOT_SW_NEED_DOWN; /* erst wenn der Automat laeuft (LOC_BOT §4) */
        else ck->sw[k] = v == 4u ? BOT_SW_NEED_DOWN : v == 3u ? BOT_SW_UP : v == 1u ? BOT_SW_MOVING : BOT_SW_DOWN;
    }
    /* Startpegel nach dem naechsten Schritt (Start nur, wenn dann alle ueber der Schwelle; FUN_00071E20) */
    ck->level_threshold = (double)rdf(cp + 0x1A8u) + 0.002;
    for (k = 0; k < 5; k++) {
        double lv = rdf(cp + 0x140u + 4u * (u32)k), rt = (double)rdf(cp + 0x190u + 4u * (u32)k) * 0.4;
        ck->level[k] = rdf(cp + 0x17Cu + 4u * (u32)k) == 0.f ? lv + rt : lv - rt;
    }
    ck->start_state = (int)rd32(cp + 0x118u);
    /* laeuft = gestartet (VT+0xC0) und Cockpit-Zustand 3; VT+0xC0 bleibt nach einem Ausstieg auf 1 (Lauf S18) */
    ck->running = rd32(lb_vt(slot) + 0xC0u) == 1u && rd8(cp + 0xCu) == 3u;
}

static void lb_world(const lb_bot_t *b, bot_world *w)
{
    u32 mask = rd32(LB_MASK), vt = lb_vt(b->slot), o = rd32(vt + 0xCu), f98 = rd32(vt + 0x98u), f9c = rd32(vt + 0x9Cu);
    int j, s, br = s_lb.mode == 1;
    bot_own *own = &w->own;
    memset(w, 0, sizeof *w);
    w->mode = br ? BOT_MODE_FFA : s_lb.mode == 2 ? BOT_MODE_CTC : BOT_MODE_CONQUEST;
    w->time_left = (double)(int)rd32(LB_LEFT) * BOT_TICK_S;
    w->valid = BOT_W_MODE | BOT_W_TIME | BOT_W_VTS | BOT_W_VT_AIM | BOT_W_VT_HP | BOT_W_VT_FIRING;
    for (j = 0; j < 10; j++) {
        bot_vt *v = &w->vt[j];
        u32 vj = lb_vt(j), oj = rd32(vj + 0xCu);
        const lb_trk_t *t = &s_lb.trk[j];
        if (!(mask >> j & 1u) || !oj || !t->have) continue;
        v->present = 1;
        v->alive = t->alive;
        v->side = br ? -1 : (int)(rd16(vj + 0x8Cu) & 1u);
        v->type = (int)rd16(vj + 0x88u);
        if (v->type < 0 || v->type >= s_map.n_vts) v->type = 0;
        v->pos.x = t->x; v->pos.y = t->y; v->pos.z = t->z;
        v->vel.x = t->vx; v->vel.z = t->vz;
        v->hull_yaw = lb_wrap(rdf(oj + 0x1Cu));
        v->aim_yaw = lb_wrap(v->hull_yaw + rdf(vj + 0x27Cu));
        v->hp = (double)t->hp;
        v->hp_max = (double)rd16(vj + 0x8Au);
        v->firing = t->fired;
        v->fired_weapon = t->fired_w;
        v->carrying = 0;
    }
    if (o) {
        own->pos = w->vt[b->slot].pos;
        own->vel = w->vt[b->slot].vel;
        own->hull_yaw = w->vt[b->slot].hull_yaw;
        own->aim_yaw = w->vt[b->slot].aim_yaw;
        own->aim_pitch = loc_arm_elev(rdf(vt + 0x278u)); /* W717: Hoehenwinkel des Arms (VT+0x278 positiv = nach unten) */
        own->hp = (double)(int)(int16_t)rd16(o);
        own->hp_max = (double)rd16(vt + 0x8Au);
        own->energy = rdf(vt + 0x528u);
        own->energy_max = rdf(vt + 0x524u);
        for (s = 0; s < 6; s++) {
            own->slot[s].weapon = lb_map_wid(s, rd16(vt + 0xE8u + 2u * (u32)s));
            own->slot[s].mag = (int)rd16(vt + 0x2CCu + 2u * (u32)s);
            own->slot[s].reserve = (int)rd8(vt + 0x2E4u + (u32)s);
        }
        own->active_main = (int)(rd8(vt + 0xFAu) % 3u);
        own->active_sub = 3 + (int)(rd8(vt + 0xFBu) % 3u);
        own->chaff = (int)rd8(vt + 0x2F8u);
        {
            unsigned lt = rd16(vt + 0x37Au);
            own->lock_target = lt < 10u ? (int)lt : -1;
            /* W668: Kandidat VT+0x384 NICHT lesen - er gilt je Sicht [0x306A6C] (lokale Kamera) und ist zwischen Clients
             * verschieden (Zwei-Client-Lauf T7: erste Abweichung, Desync); die KI schaetzt ihn aus dem Zielarm (bot_lock_cone) */
            own->lock_cand = -1;
        }
        if (f98 & 0x800000u) { /* von einem Gegner gelockt: wer, sieht der Pilot am Lock-Hinweis nicht genau -> Spur */
            for (j = 0; j < 10; j++)
                if (j != b->slot && (mask >> j & 1u) && rd16(lb_vt(j) + 0x37Au) == (unsigned)b->slot) own->locked_by |= (uint16_t)(1u << j);
        }
        own->missile_alarm = (f9c >> 30) & 1u;
        own->probe[0] = (f98 & 0x80u) ? 15.0 : 40.0;  /* Sonde seitlich (Bit 7), vorn (Bit 9), seitlich (Bit 8), 30 m */
        own->probe[1] = (f98 & 0x200u) ? 15.0 : 40.0;
        own->probe[2] = (f98 & 0x100u) ? 15.0 : 40.0;
        /* W663: im Wasser nach Tiefe (Spiegel - VT-Hoehe > 1 m); Bit 3 allein zeigte ~9 m tief stehende VTs nicht an (Lauf I3M2) */
        own->in_water = ((f98 >> 3) & 1u) || ((s_map.valid & BOT_M_WATER) && s_map.water_level - own->pos.y > 1.0);
        own->out_of_zone = (f98 >> 10) & 1u;
        own->scope = (f98 >> 2) & 1u;
        /* W685: FSS - Umschalter FUN_000B2AB0 (Pad 0x18 = Satz-Bit 14, nur VT+0x868 > 0) schaltet VT+0x94 Bit 16; FUN_000CCFB0 zielt
         * damit unter Lock auf den Abfangpunkt (FUN_000D3550) statt auf das Ziel. Spielzustand des VT (in jedem Client gleich). */
        own->fss = (rd32(vt + 0x94u) >> 16) & 1u;
        own->fss_avail = (int)rd32(vt + 0x868u) > 0;
        /* W702: Gleichgewicht - Bit 22 = Lampe BLNC (Cockpit, LOC_BOOT §Lampen), Bit 6 = VT kippt (folgt der Lampe bei vollem Drehhebel
         * mit hohem Tempo; danach Sturz). Spielzustand des VT (in jedem Client gleich). */
        own->balance = ((f98 >> 22) & 1u ? BOT_BAL_WARN : 0) | ((f98 >> 6) & 1u ? BOT_BAL_TIP : 0);
        /* W691 Ausstiegsfenster (w245_decall, LOC_BOT_AI §18.5): zerstoert = VT+0x94 Bit 13, ausgestiegen = Bit 14, VT aus dem Spiel = Bit 31,
         * gesperrt (KIA nach ~100 Ticks) = VT+0x98 Bit 25. Preis VT+0x97C (Conquest-Abzug). Spielzustand des VT (in jedem Client gleich). */
        {
            u32 f94 = rd32(vt + 0x94u);
            own->wreck = (f94 & 0x2000u) && !(f94 & 0x80004000u) && !(f98 & 0x2000000u);
            own->price = (double)(int)rd32(vt + 0x97Cu);
        }
        lb_cockpit(b->slot, &own->cockpit);
        /* W668: anfliegende fremde Geschosse (naechste zuerst, hoechstens BOT_MAX_PROJ; die KI waehlt die Bedrohung) */
        for (j = 0; j < s_lb.npj; j++) {
            const lb_pj_t *q = &s_lb.pj[j];
            double rx = q->x - own->pos.x, rz = q->z - own->pos.z, d2 = rx * rx + rz * rz;
            int k;
            if (q->owner == b->slot || d2 > 1500.0 * 1500.0 || rx * (q->vx - own->vel.x) + rz * (q->vz - own->vel.z) >= 0.0) continue;
            for (k = w->n_proj; k > 0; k--) { /* sortiert einfuegen (Abstand, bei Gleichstand Listenreihenfolge) */
                const bot_proj *e = &w->proj[k - 1];
                double ex = e->pos.x - own->pos.x, ez = e->pos.z - own->pos.z;
                if (ex * ex + ez * ez <= d2) break;
                if (k < BOT_MAX_PROJ) w->proj[k] = *e;
            }
            if (k >= BOT_MAX_PROJ) continue;
            w->proj[k].id = q->id;
            w->proj[k].pos.x = q->x; w->proj[k].pos.y = q->y; w->proj[k].pos.z = q->z;
            w->proj[k].vel.x = q->vx; w->proj[k].vel.y = q->vy; w->proj[k].vel.z = q->vz;
            w->proj[k].age = q->age;
            w->proj[k].owner = q->owner;
            w->proj[k].target = q->target;
            w->proj[k].weapon = q->weapon;
            w->proj[k].guided = q->guided; /* W727 */
            if (w->n_proj < BOT_MAX_PROJ) w->n_proj++;
        }
        w->valid |= BOT_W_PROJ;
        w->valid |= BOT_W_OWN_POS | BOT_W_OWN_AIM | BOT_W_OWN_HP | BOT_W_OWN_ENERGY | BOT_W_OWN_WEAPONS | BOT_W_OWN_CHAFF |
                    BOT_W_OWN_LOCK | BOT_W_OWN_LOCKED_BY | BOT_W_OWN_MISSILE | BOT_W_OWN_PROBE | BOT_W_OWN_WATER |
                    BOT_W_OWN_ZONE | BOT_W_COCKPIT | BOT_W_OWN_SCOPE | BOT_W_OWN_FSS | BOT_W_OWN_BALANCE | BOT_W_OWN_WRECK;
    }
    if (s_lb.mode == 0) { /* W691: Conquest-Kasse je Seite (LOC_RESPAWN §1.3) */
        w->side_pts[0] = (double)(int)rd32(LB_SIDEPTS);
        w->side_pts[1] = (double)(int)rd32(LB_SIDEPTS + 4u);
        w->valid |= BOT_W_SIDE_PTS;
    }
    if (s_lb.mode == 0) {
        u32 nb = rd32(LB_NBASE);
        for (j = 0; j < (int)nb && j < BOT_MAX_BASES; j++) {
            u32 rec = LB_BASE0 + (u32)j * 0x4Cu, ob = rd32(rec + 0x48u), own_s = rd32(rec);
            if (!ob) continue;
            w->base[w->n_bases].pos.x = rdf(ob + 0xCu) / 100.0;
            w->base[w->n_bases].pos.y = rdf(ob + 0x10u) / 100.0;
            w->base[w->n_bases].pos.z = rdf(ob + 0x14u) / 100.0;
            w->base[w->n_bases].radius = 100.0;
            w->base[w->n_bases].owner = own_s <= 1u ? (int)own_s : -1;
            w->base[w->n_bases].gi = j;
            { /* W702: Eroberungsfortschritt gegnerischer Plaetze (+0x0C + 4 p, 0..600; LOC_RESPAWN §2) */
                int p, ce = 0;
                for (p = 0; p < 10; p++) {
                    int pr = (int)rd32(rec + 0x0Cu + 4u * (u32)p);
                    if (p != b->slot && (int)(rd16(lb_vt(p) + 0x8Cu) & 1u) != b->side && pr > ce) ce = pr;
                }
                w->base[w->n_bases].cap_enemy = ce > 600 ? 600 : ce;
            }
            w->n_bases++;
        }
        if (w->n_bases) w->valid |= BOT_W_BASES;
    } else if (s_lb.mode == 2) {
        u32 ot = rd32(LB_OBJT);
        for (j = 0; j < 2 && ot; j++) {
            u32 idx = rd32(LB_CONT0 + 4u * (u32)j);
            if (idx > 4096u) continue;
            w->container[w->n_containers].pos.x = rdf(ot + idx * 0x60u + 0xCu) / 100.0;
            w->container[w->n_containers].pos.y = rdf(ot + idx * 0x60u + 0x10u) / 100.0;
            w->container[w->n_containers].pos.z = rdf(ot + idx * 0x60u + 0x14u) / 100.0;
            w->container[w->n_containers].carrier = -1;
            w->n_containers++;
        }
        if (w->n_containers) w->valid |= BOT_W_CONTAINERS;
    }
}

/* ================= Satz erzeugen ================= */
static void lb_bit(uint8_t *in, int b) { in[b >> 3] |= (uint8_t)(1u << (b & 7)); }

/* STANDBY (Basiswahl, Cockpit-Zustand 0; VT+0x98 Bit 28): Spielablauf ueber Eingaben (LOC_RESPAWN §1.3/§4.1, W703), die Wahl trifft die KI
 * (bot_respawn_base). Zeiger VT+0x978 (bleibt ueber Leben stehen), gewaehlt VT+0x974 (-1 = keine), Countdown VT+0x970. Ein Zeigerschritt
 * = Sichthebel x (Satz-Byte 12) einen Tick ausgelenkt (< 0: naechste eigene Basis mit Rang_x + 1, sonst - 1; Rang_x = Basis+0x40), dann
 * neutral; Bestaetigen = Hauptwaffe (Bit 6) antippen - Umschalter, ein zweiter Druck hebt die Wahl auf. Nie Bit 4 (Aufgabe-Dialog).
 * Nach jeder Eingabe LB_RSP_WAIT Entnahmen warten (Entnahme k wirkt im Spieltick k, gelesen wird Tick k - 2). */
#define LB_RSP_WAIT 5
static int lb_standby(lb_bot_t *b, u32 k, uint8_t in[14])
{
    u32 vt = lb_vt(b->slot), cp = lb_cp(b->slot), f98 = rd32(vt + 0x98u);
    unsigned st = rd8(cp + 0xCu);
    int cho, cur, tgt = -1, nb, i, hold = 0;
    /* STANDBY nur am Cockpit-Zustand: nach einem Ausstieg bleibt VT+0xC0 (gestartet) auf 1 (Lauf S18), der Bot muss
     * trotzdem Basis waehlen und neu ausruecken */
    if (!(st == 0u || (f98 & LB_STATE))) {
        if (b->rsp_in && b->t_run) b->rsp_out++; /* W691: STANDBY verlassen = wieder ausgerueckt */
        b->rsp_in = 0;
        b->rsp_wait = 0;
        return 0;
    }
    if (!b->rsp_in) { b->rsp_in = 1; b->rsp_cash_now = 0; if (b->t_run) b->rsp_n++; } /* W691: neue STANDBY-Phase (nicht der Missionsstart) */
    if (s_lb.mode == 0 && b->t_run && (int)rd32(LB_SIDEPTS + 4u * (u32)(b->side & 1)) <= (int)rd32(vt + 0x97Cu)) { /* W691: Kasse leer */
        b->rsp_cash_ticks++;
        if (!b->rsp_cash_now) { b->rsp_cash_now = 1; b->rsp_cash_ev++; }
    }
    memset(in, 0, 14);
    in[8] = 1;
    cho = (int)rd32(vt + 0x974u);
    cur = (int)rd32(vt + 0x978u);
    nb = (int)rd32(LB_NBASE);
    if (rd8(vt + 0x522u)) { in[12] = 0x60; return 1; } /* Aufgabe-Dialog offen (nie selbst geoeffnet): auf "nein" stellen */
    /* Wahl erst beim Neustart (schon einmal gelaufen, t_run aus dem Spielzustand, auf allen Clients gleich): das erste Ausruecken
     * bleibt an der Startbasis der Mission - Fahrtest W702 Mission 11: Seite 0 rueckte geschlossen an der vorderen Basis 1 aus und
     * verkeilte sich 400 m davor in der Ausfahrt (106 Nachbar-Ereignisse, fest 5 -> 60 s/Bot).
     * W727 (#223): Plan je Entnahme (auch waehrend der Eingabe-Pausen): Basis (nur Conquest, Basenliste) und Warten ohne Alternative
     * (alle Modi) - bot_respawn_plan, nur Spielzustand und Bot-Zustand */
    if (s_lb.map_ok && b->inited && b->t_run) {
        u32 h0 = b->st.ctr.rsp_hold;
        lb_world(b, &s_world);
        hold = bot_respawn_plan(&b->st, &s_world, &s_map, (int64_t)k, &i);
        if (i >= 0 && nb > 0 && nb <= BOT_MAX_BASES) tgt = s_world.base[i].gi;
        if (g_cfg.loc_bots_diag && b->st.ctr.rsp_hold != h0) /* DIAG W727: Warten beginnt (Basis bzw. Ausrueckpunkt heiss, keine Alternative) */
            HLOG_I("LOCBOT-RSP B%d k=%u Seite %d warten bis k=%d (Basis %d, frueh=%u, Modus %d)", b->slot, k, b->side, b->st.rsp_hold_until, tgt,
                   b->st.ctr.rsp_early, s_lb.mode);
    }
    if (b->rsp_wait > 0) { b->rsp_wait--; return 1; }
    if (tgt < 0 || tgt >= nb || (int)rd32(LB_BASE0 + (u32)tgt * 0x4Cu) != b->side) tgt = cur; /* egal / nicht eigen: Zeiger */
    if (cho == -1 && cur != tgt && cur >= 0 && cur < nb) {
        /* kuerzerer Umlauf ueber die eigenen Basen nach Rang_x: Schritte in Richtung Rang + 1 */
        int rc = (int)rd32(LB_BASE0 + (u32)cur * 0x4Cu + 0x40u), rt = (int)rd32(LB_BASE0 + (u32)tgt * 0x4Cu + 0x40u), up = 0, n = 0;
        for (i = 0; i < nb; i++) {
            int r = (int)rd32(LB_BASE0 + (u32)i * 0x4Cu + 0x40u);
            if ((int)rd32(LB_BASE0 + (u32)i * 0x4Cu) != b->side) continue;
            n++;
            if ((rt > rc && r > rc && r <= rt) || (rt < rc && (r > rc || r <= rt))) up++; /* eigene Basen auf dem Weg Rang + 1 bis tgt */
        }
        in[12] = (uint8_t)(int8_t)(2 * up <= n ? -0x60 : 0x60);
        b->rsp_steps++;
        b->rsp_wait = LB_RSP_WAIT;
    } else if (hold) {
        /* W727: warten (keine kalte Basis) - nicht bestaetigen; eine schon bestaetigte Wahl bei laufendem Countdown (> 40) aufheben */
        if (cho >= 0 && (int)rd32(vt + 0x970u) > 40) {
            lb_bit(in, LB_B_FIRE);
            b->rsp_wait = LB_RSP_WAIT;
        }
    } else if (cho == -1 && (s_lb.mode != 0 || (int)rd32(LB_SIDEPTS + 4u * (u32)(b->side & 1)) > (int)rd32(vt + 0x97Cu))) {
        /* Zeiger steht auf der Wunschbasis: bestaetigen - nur wenn die Seitenpunkte den Startpreis decken (sonst loescht das Spiel die
         * Wahl jeden Tick, LOC_RESPAWN §1.3 Schritt 4; Lauf R6: 70 Bestaetigungen bei leerer Kasse) */
        lb_bit(in, LB_B_FIRE);
        b->rsp_picks++;
        b->rsp_wait = LB_RSP_WAIT;
        if (g_cfg.loc_bots_diag && b->rsp_picks <= 30u) { /* DIAG: Wahl mit Besitz je Basis (Besitzer/Fortschritt Gegner) */
            char ln[160];
            int o = 0;
            for (i = 0; i < s_world.n_bases && o < 150; i++)
                o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %d:%d/%d", s_world.base[i].gi, s_world.base[i].owner,
                                 s_world.base[i].cap_enemy);
            ln[o > 0 ? o : 0] = 0;
            HLOG_I("LOCBOT-RSP B%d k=%u Seite %d Basis %d bestaetigt (Zeigerschritte bisher %u, Countdown %d) Basen%s", b->slot, k, b->side,
                   tgt, b->rsp_steps, (int)rd32(vt + 0x970u), ln);
        }
    } else if (cho >= 0 && cho != tgt && (int)rd32(vt + 0x970u) > 40) { /* Wunsch geaendert (Basis gekippt/erobert): Wahl aufheben, neu waehlen */
        lb_bit(in, LB_B_FIRE);
        b->rsp_wait = LB_RSP_WAIT;
    }
    return 1;
}

static int lb_own_sync(uint8_t *out)
{
    u32 me = rd32(LB_ME), r, e;
    int rd;
    if (me > 9u) return 0;
    if (rd32(LB_TAKEN) >> me & 1u) {
        *out = (uint8_t)rd32(LB_SYNC + me * 4u);
        return 1;
    }
    r = LB_RING + me * 0xE08u;
    if (rd8(r + 4u) == 1u) return 0; /* eigener Ring leer: spaeter */
    rd = *(volatile const int16_t *)(uintptr_t)r;
    if (rd < 0 || rd > 0x7F) return 0;
    e = r + 8u + (u32)rd * 0x1Cu;
    *out = (uint8_t)rd8(e + 4u + 1u);
    return 1;
}

static double lb_ammo(const bot_world *w)
{
    double sum = 0.0;
    int s;
    for (s = 0; s < 6; s++) {
        uint16_t wi = w->own.slot[s].weapon;
        if (wi == BOT_NONE || wi >= s_map.n_weapons) continue;
        sum += (double)w->own.slot[s].mag + (double)w->own.slot[s].reserve * (double)s_map.weapon[wi].mag;
    }
    return sum;
}

/* W663: Bodenhoehe (m) bilinear aus dem Hoehenraster der Bot-Karte, Steigung (Betrag) am Punkt - nur fuer Kennzahlen */
static double lb_ground(double x, double z)
{
    double fx, fz, h00, h10, h01, h11;
    int i, j;
    if (!(s_map.valid & BOT_M_HEIGHT) || s_map.h_cell <= 0.0) return 0.0;
    fx = (x - s_map.h_x0) / s_map.h_cell;
    fz = (z - s_map.h_z0) / s_map.h_cell;
    if (fx < 0.0) fx = 0.0;
    if (fz < 0.0) fz = 0.0;
    if (fx > s_map.hw - 1.001) fx = s_map.hw - 1.001;
    if (fz > s_map.hh - 1.001) fz = s_map.hh - 1.001;
    i = (int)fx;
    j = (int)fz;
    fx -= i;
    fz -= j;
    h00 = s_map.height[j * s_map.hw + i];
    h10 = s_map.height[j * s_map.hw + i + 1];
    h01 = s_map.height[(j + 1) * s_map.hw + i];
    h11 = s_map.height[(j + 1) * s_map.hw + i + 1];
    return (h00 * (1 - fx) + h10 * fx) * (1 - fz) + (h01 * (1 - fx) + h11 * fx) * fz;
}

static double lb_slope_here(double x, double z)
{
    double gx = (lb_ground(x + 25.0, z) - lb_ground(x - 25.0, z)) / 50.0, gz = (lb_ground(x, z + 25.0) - lb_ground(x, z - 25.0)) / 50.0;
    return sqrt(gx * gx + gz * gz);
}

/* Kennzahlen nach einem bot_think (nur Zahlen; der Satz selbst wird nicht gespeichert oder geloggt) */
/* DIAG W717: Lock-Kandidat des Spiels nachrechnen (FUN_000B4C90, Konstanten 0x1EDC80 = 60, 0x1ED5A0 = 1/55, 0x1ECD3C = 10,
 * 0x1F0D64 = 4e-6, Radius-Tabelle 0x276D8C + Typ * 0x20 in cm) - nur Zahlen aus dem Spielstand, nur Labor */
static void lb_lockdiag(lb_kpi_t *q, int me, int tgt, int type)
{
    u32 vt = lb_vt(me), tv = lb_vt(tgt), to = rd32(tv + 0xCu);
    double ex, ey, ez, ux, uy, uz, ul, tx, ty, tz, td, al, px, py, pz, R, X, r;
    if (!to || type < 0 || type >= 35) return;
    ex = rdf(vt + 0x39Cu); ey = rdf(vt + 0x3A0u); ez = rdf(vt + 0x3A4u);
    ux = rdf(vt + 0x348u) - ex; uy = rdf(vt + 0x34Cu) - ey; uz = rdf(vt + 0x350u) - ez;
    tx = rdf(to + 0xCu) - ex; ty = rdf(to + 0x10u) - ey; tz = rdf(to + 0x14u) - ez;
    ul = sqrt(ux * ux + uy * uy + uz * uz);
    td = sqrt(tx * tx + ty * ty + tz * tz);
    if (ul < 1.0 || td < 1.0) return;
    ux /= ul; uy /= ul; uz /= ul;
    al = tx * ux + ty * uy + tz * uz;
    px = tx - al * ux; py = ty - al * uy; pz = tz - al * uz;
    R = rdf(0x276D8Cu + (u32)type * 0x20u);
    X = rdf(vt + 0x414u);
    r = (60.0 - X) / 55.0 * 4e-5 * td * R;
    if (r < R) r = R;
    if (r < 1.0) return;
    if (q->ld_n == 0u) { /* DIAG W717: Knotenhoehen ueber dem Objektursprung (m) - Auge (Modell-Byte +0x0B) und Zielknoten (Byte +1) */
        u32 mtab = rd32(0x560BD4u); /* W719: DAT_00560BD4 haelt den Zeiger auf die Modelltabelle (FUN_000B0C00) - W717 las die Tabelle an 0x560BD4 selbst */
        u32 oo = rd32(vt + 0xCu), mo = oo && mtab ? rd32(mtab + (u32)rd16(oo + 2u) * 4u) : 0u, mt = mtab ? rd32(mtab + (u32)rd16(to + 2u) * 4u) : 0u;
        u32 nt = rd32(to + 0x50u) + (u32)rd8(mt + 1u) * 0x1E0u + 0x130u;
        if (oo && mo && mt)
            HLOG_I("LOCBOT-DIAG: Knoten B%d typ=%d auge=%.2f m | Ziel typ=%d knoten=%.2f m (x/z-Versatz %.2f/%.2f m)", me,
                   s_lb.trk[me].have ? (int)rd16(oo + 2u) : -1, (ey - rdf(oo + 0x10u)) / 100.0, type, (rdf(nt + 4u) - rdf(to + 0x10u)) / 100.0,
                   (rdf(nt) - rdf(to + 0xCu)) / 100.0, (rdf(nt + 8u) - rdf(to + 0x14u)) / 100.0);
    }
    if ((q->ld_n % 200u) == 0u && q->ld_n < 1200u) /* DIAG W717: Rohwerte (cm, rad) */
        HLOG_I("LOCBOT-DIAG: Lockroh B%d n=%u auge=(%.0f,%.0f,%.0f) strahl=(%.3f,%.3f,%.3f) ziel=(%.0f,%.0f,%.0f) nick278=%.4f gier27c=%.4f rumpf=%.4f R=%.0f r=%.0f kand=%u",
               me, q->ld_n, ex, ey, ez, ux, uy, uz, tx, ty, tz, rdf(vt + 0x278u), rdf(vt + 0x27Cu), rdf(rd32(vt + 0xCu) + 0x1Cu), R, r,
               (unsigned)rd16(vt + 0x384u));
    q->ld_n++;
    q->ld_cand += rd16(vt + 0x384u) == (unsigned)tgt;
    q->ld_none += rd16(vt + 0x384u) == 0xFFFFu;
    q->ld_front += al > 0.0;
    q->ld_in += al > 0.0 && px * px + py * py + pz * pz <= r * r;
    q->ld_h += sqrt(px * px + pz * pz) / r;
    q->ld_v += fabs(py) / r;
    q->ld_x += X;
    q->ld_ang += r / td;
    q->ld_d += td / 100.0;
}

static void lb_kpi(lb_bot_t *b, const bot_world *w, const uint8_t in[14], u32 k)
{
    lb_kpi_t *q = &b->kpi;
    double du = 0.0; /* W702: in diesem Tick verbrauchte Schuss */
    int s, fire = (in[0] >> 6) & 1, gas = in[7] > 12, turning = abs((int)(int8_t)in[9]) >= 64;
    const lb_trk_t *t = &s_lb.trk[b->slot];
    if (!t->have || !t->alive) return;
    q->alive_ticks++;
    { /* W702: Lage dieses Ticks fuer "erhaltene Treffer je Lage" (Abstand/Anzahl aus der Spur, Gegner = andere Seite) */
        double dmin = 1e9, v = sqrt(t->vx * t->vx + t->vz * t->vz);
        int j, nn = 0, *x = q->sx_cur, z, wv = b->st.ctr.weave != q->sx_weave, ct = b->st.ctr.contact != q->sx_contact;
        for (j = 0; j < 10 && j < BOT_MAX_VT; j++) {
            const lb_trk_t *e = &s_lb.trk[j];
            double dx, dz, dd;
            if (j == b->slot || !e->have || !e->alive || !w->vt[j].present || w->vt[j].side == b->side) continue;
            dx = e->x - t->x;
            dz = e->z - t->z;
            dd = sqrt(dx * dx + dz * dz);
            if (dd < dmin) dmin = dd;
            if (dd < 500.0) nn++;
        }
        x[0] = LB_SX_DIST + (dmin < 150.0 ? 0 : dmin < 300.0 ? 1 : dmin < 500.0 ? 2 : dmin < 800.0 ? 3 : 4);
        x[1] = LB_SX_INT + (b->st.intent >= 0 && b->st.intent < BOT_INT_COUNT ? b->st.intent : 0);
        x[2] = LB_SX_SPD + (v < 1.5 ? 0 : v < 6.0 ? 1 : v < 12.0 ? 2 : 3);
        x[3] = LB_SX_MAN + (b->st.evade_until > (int)k ? 0 : wv ? 1 : 2);
        x[4] = LB_SX_LOCK + (w->own.locked_by != 0);
        x[5] = LB_SX_FIRE + fire;
        x[6] = LB_SX_NEAR + (nn > 3 ? 3 : nn);
        x[7] = LB_SX_CONT + ct;
        q->ct_now = ct;
        { /* W717: Lock -> erster Abzug */
            int lk = w->own.lock_target >= 0 && w->own.lock_target == b->st.target;
            if (lk && !q->lf_on) { q->lf_on = 1; q->lf_t0 = k; q->lf_shot = 0; q->lf_locks++; }
            if (!lk && q->lf_on) { q->lf_on = 0; if (!q->lf_shot) q->lf_lost++; }
            if (lk && fire && !q->lf_shot) { q->lf_shot = 1; q->lf_sum += k - q->lf_t0; q->lf_n++; }
            if (lk && ct && !fire) q->lf_nofire++;
            if (lk && ct && !q->lc_on) { q->lc_on = 1; q->lc_t0 = k; q->lc_shot = 0; }
            if (!(lk && ct) && q->lc_on) { q->lc_on = 0; if (!q->lc_shot) q->lc_lost++; }
            if (lk && ct && fire && !q->lc_shot) { q->lc_shot = 1; q->lc_sum += k - q->lc_t0; q->lc_n++; }
        }
        if (ct) {
            q->ct_ticks++;
            q->ct_fire += (u32)fire;
            q->ct_lock += w->own.lock_target >= 0 && w->own.lock_target == b->st.target;
            q->ct_fss += (u32)(w->own.fss & 1);
            if (b->st.target >= 0 && b->st.target < 10 && s_lb.trk[b->st.target].have) {
                double ex = s_lb.trk[b->st.target].x - t->x, ez = s_lb.trk[b->st.target].z - t->z, ed = sqrt(ex * ex + ez * ez);
                q->ct_band[ed < 200.0 ? 0 : ed < 400.0 ? 1 : ed < 700.0 ? 2 : 3]++;
            }
            if (g_cfg.loc_bots_diag && b->st.target >= 0 && b->st.target < 10 && w->own.lock_target != b->st.target)
                lb_lockdiag(q, b->slot, b->st.target, w->vt[b->st.target].type);
        }
        {
            u32 f98 = rd32(lb_vt(b->slot) + 0x98u), rise = f98 & ~q->f98_prev;
            x[8] = LB_SX_F6 + ((f98 >> 6) & 1u);
            x[9] = LB_SX_BLNC + ((f98 >> 22) & 1u);
            { /* Klasse aus Tempo und Drehhebel dieses Satzes */
                int lv = abs((int)(int8_t)in[9]), vb = v < 5.0 ? 0 : v < 10.0 ? 1 : v < 15.0 ? 2 : v < 20.0 ? 3 : v < 25.0 ? 4 : 5;
                int c2 = vb * 4 + (lv < 32 ? 0 : lv < 64 ? 1 : lv < 96 ? 2 : 3);
                q->bal_t[c2]++;
                if (rise & 0x400000u) q->bal_on[c2]++;
                if (rise & 0x40u) q->bal_f6[c2]++;
            }
            if (rise & 0x40u) q->f6_n++;
            if (rise & 0x400000u) q->f22_n++;
            if ((rise & 0x400040u) && g_cfg.loc_bots_diag && q->f6_log++ < 40u) /* DIAG: Lage beim Setzen von Bit 6 / BLNC */
                HLOG_I("LOCBOT-DIAG: Flag98 B%d k=%u %s%s v=%.1f gier=%.2f gang=%d gas=%d dreh=%d seite=%d dodge=%d f98=%08X", b->slot, k,
                       (rise & 0x40u) ? "Bit6 " : "", (rise & 0x400000u) ? "BLNC " : "", v, w->own.hull_yaw, (int)(in[8] & 0x0F) - 1, in[7],
                       (int)(int8_t)in[9], (int)(int8_t)in[5], b->st.evade_until > (int)k, f98);
            q->f98_prev = f98;
        }
        for (z = 0; z < LB_SX_DIMS; z++) q->sx_t[x[z]]++;
        q->sx_weave = b->st.ctr.weave;
        q->sx_contact = b->st.ctr.contact;
    }
    { /* W663 Ausruecken: Lauf beginnt (run_since, Cockpit laeuft) -> Startpunkt merken; erledigt bei 200 m Abstand,
       * Tod vorher = Fehlschlag */
        if (q->dep_open && q->deaths != q->dep_deaths) { q->dep_fail++; q->dep_open = 0; }
        if (b->st.run_since > 0 && b->st.run_since != q->dep_run) {
            q->dep_run = b->st.run_since;
            q->dep_x = t->x;
            q->dep_z = t->z;
            q->dep_k = (u32)b->st.run_since;
            q->dep_deaths = q->deaths;
            q->dep_open = 1;
        } else if (q->dep_open && (t->x - q->dep_x) * (t->x - q->dep_x) + (t->z - q->dep_z) * (t->z - q->dep_z) >= 200.0 * 200.0) {
            u32 d = k - q->dep_k;
            q->dep_open = 0;
            q->dep_n++;
            q->dep_sum += d;
            if (d > q->dep_max) q->dep_max = d;
        }
    }
    if (!q->ammo0) q->ammo0 = lb_ammo(w);
    {
        double a = lb_ammo(w);
        /* W696: nur Abnahmen durch Schuesse (hoechstens 30 je Tick; Zerstoerung leert die Slots nicht als Verbrauch) */
        du = a < q->ammo_now && q->ammo_now - a <= 30.0 ? q->ammo_now - a : 0.0;
        q->ammo_used += du;
        q->ammo_now = a;
    }
    if (!q->half_set && rd32(LB_DUR) > 0u && rd32(LB_LEFT) <= rd32(LB_DUR) / 2u) { /* Missionsmitte nach Spieluhr */
        q->ammo_half = lb_ammo(w);
        q->half_set = 1;
    }
    if (t->fired) { /* Schuss: Magazin eines Slots sank (Spur) */
        int ls = -1;
        for (s = 0; s < 6; s++)
            if (w->own.slot[s].weapon != BOT_NONE && w->own.slot[s].weapon == t->fired_w) { ls = s; break; }
        b->last_fired_slot = ls;
        if (ls >= 0) q->cls_shots[lb_wslot_class(b, ls)]++;
        if (ls >= 0 && q->ct_now) { q->ct_shots[lb_wslot_class(b, ls)]++; q->ct_rounds[lb_wslot_class(b, ls)] += du; }
        if (b->st.target >= 0 && b->st.target < 10 && s_lb.trk[b->st.target].have) {
            double dx = s_lb.trk[b->st.target].x - t->x, dz = s_lb.trk[b->st.target].z - t->z;
            q->eng_sum += sqrt(dx * dx + dz * dz);
            q->eng_n++;
            { double dd = sqrt(dx * dx + dz * dz); q->band_shots[dd < 200.0 ? 0 : dd < 400.0 ? 1 : dd < 700.0 ? 2 : 3]++; }
            { /* W663: Zielfehler beim Schuss = Arm-Gier gegen Peilung zum Ziel (rad), getrennt mit/ohne Lock auf dieses Ziel */
                double e = fabs(lb_wrap(w->own.aim_yaw - bot_atan2(dx, dz)));
                int lk = w->own.lock_target == b->st.target;
                q->shots_lk[lk]++;
                b->last_shot_lock = lk;
                q->shots_fss[w->own.fss & 1]++;
                b->last_shot_fss = w->own.fss & 1;
                if (!lk && g_cfg.loc_bots_diag && q->aim_log++ < 12u) { /* DIAG: Hebel-Soll, Arm-Ist, Ziel relativ zum Rumpf (rad) */
                    double hull = rdf(rd32(lb_vt(b->slot) + 0xCu) + 0x1Cu), cmd = (int8_t)in[10] * s_map.vm.aim_x_per_unit;
                    HLOG_I("LOCBOT-DIAG: Ziel B%d k=%u d=%.0f Hebel %d -> soll %+.3f ist %+.3f ziel %+.3f (rad rel. Rumpf) Nick soll %+.3f ist %+.3f",
                           b->slot, k, sqrt(dx * dx + dz * dz), (int8_t)in[10], cmd, rdf(lb_vt(b->slot) + 0x27Cu), lb_wrap(bot_atan2(dx, dz) - hull),
                           (int8_t)in[11] * s_map.vm.aim_y_per_unit, w->own.aim_pitch);
                }
                if (!lk) { /* Nickfehler: Arm-Nick gegen Hoehenwinkel zum Ziel (Ziel +9 m, Waffe +14 m wie vm), nur ohne Lock */
                    double dy = (s_lb.trk[b->st.target].y + 9.0) - (t->y + 14.0), pe = w->own.aim_pitch - bot_atan2(dy, sqrt(dx * dx + dz * dz) + 1.0);
                    q->pitch_sum += pe;
                    q->pitch_abs += fabs(pe);
                }
                q->aimerr_sum[lk] += e;
                q->aimerr_n[lk]++;
                if (e < 0.03) q->aimerr_ok[lk]++;
            }
        }
    }
    if (w->own.lock_target >= 0 && w->own.lock_target < 10 && !fire) { /* Lock ohne Feuer auf > 70 % Reichweite */
        uint16_t wi = w->own.slot[w->own.active_main].weapon;
        const lb_trk_t *tg = &s_lb.trk[w->own.lock_target];
        if (wi != BOT_NONE && wi < s_map.n_weapons && tg->have) {
            double dx = tg->x - t->x, dz = tg->z - t->z;
            if (sqrt(dx * dx + dz * dz) > 0.7 * s_map.weapon[wi].r_max) q->lockfar++;
        }
    }
    { /* W663 Gelaende: Wasser (Flag des Spiels), Hang laengs der Fahrt (Hoehenraster), Gang aus dem Satz */
        int g = in[8] & 0x0F, gi = g <= 0 ? 0 : g >= 2 ? g - 1 : -1; /* Byte 8: 0 R, 1 N, 2..6 = 1.-5. */
        double v = sqrt(t->vx * t->vx + t->vz * t->vz), sl = 0.0;
        if (v > 1.0 && (s_map.valid & BOT_M_HEIGHT)) {
            double ux = t->vx / v, uz = t->vz / v;
            sl = (lb_ground(t->x + 25.0 * ux, t->z + 25.0 * uz) - lb_ground(t->x - 25.0 * ux, t->z - 25.0 * uz)) / 50.0;
        }
        if (w->own.in_water) {
            q->wat_ticks++;
            if (!q->was_in_water) q->wat_entries++;
            if (gi >= 0 && gi < 6) q->wat_gear[gi]++;
            q->wat_v += v;
            if ((s_map.valid & BOT_M_WATER) && s_map.water_level - t->y > q->wat_depth_max) q->wat_depth_max = s_map.water_level - t->y;
        } else if (sl >= 0.15) {
            q->up_ticks++;
            if (gi >= 0 && gi < 6) q->up_gear[gi]++;
            q->up_v += v;
        } else if (sl <= -0.15) q->dn_ticks++;
        else if (gas) { q->flat_ticks++; q->flat_v += v; }
        if (g_cfg.loc_bots_waterstat && gas && b->vt >= 0 && b->vt < 64 && (s_map.valid & BOT_M_WATER)) { /* DIAG: Watttiefe je VT-Typ */
            double dep = s_map.water_level - t->y;
            int bin = dep < 0.5 ? -1 : dep < 2.0 ? 0 : dep < 4.0 ? 1 : dep < 6.0 ? 2 : dep < 8.0 ? 3 : dep < 10.0 ? 4 : 5;
            if (bin >= 0) s_wstat[b->vt][bin][v > 3.0 ? 0 : v < 0.5 ? 1 : 2]++;
        }
        if (g_cfg.loc_bots_diag && w->own.in_water != (int)q->was_in_water && q->wat_entries <= 6u) /* DIAG: Wasser ein/aus (Zeitpunkt fuer Aufnahmen) */
            HLOG_I("LOCBOT-DIAG: Wasser B%d %s k=%u pos=(%.0f,%.0f) Tiefe %.1f m Gang %d v=%.1f", b->slot, w->own.in_water ? "ein" : "aus", k, t->x,
                   t->z, (s_map.valid & BOT_M_WATER) ? s_map.water_level - t->y : 0.0, gi < 0 ? 0 : gi == 0 ? -1 : gi, v);
        q->was_in_water = w->own.in_water;
        b->terr_slope = sl;
        if (g_cfg.loc_bots_gearprobe) { /* DIAG: Tempo je Gang (nach 5 s im Gang), Vollgas, kaum Drehen, kein Seitenschritt */
            int cl;
            double dep = (s_map.valid & BOT_M_WATER) ? s_map.water_level - t->y : 0.0;
            if (gi != b->gp_gear) { b->gp_gear = gi; b->gp_since = k; }
            /* Klassen: flach, auf .08/.2/.35/.5/.7, ab, Wasser < 3 / 3-6 / 6-10 / >= 10 m (Tiefe = Spiegel - VT-Hoehe) */
            cl = dep >= 0.5 ? (dep >= 10.0 ? 10 : dep >= 6.0 ? 9 : dep >= 3.0 ? 8 : 7)
                 : sl >= 0.7 ? 5 : sl >= 0.5 ? 4 : sl >= 0.35 ? 3 : sl >= 0.2 ? 2 : sl >= 0.08 ? 1 : sl <= -0.15 ? 6 : 0;
            if (gi >= 1 && gi <= 5 && k - b->gp_since >= 100u && (cl >= 7 || !q->stuck_cur) && in[7] == 255 && in[5] == 0 && abs((int)(int8_t)in[9]) <= 30) {
                b->gp_v[gi - 1][cl] += v;
                b->gp_n[gi - 1][cl]++;
            }
        }
    }
    /* festgefahren: Gas, aber < 1,5 m in 40 Ticks */
    if (k - b->k40 >= 40u || !b->k40) {
        double dx = t->x - b->px40, dz = t->z - b->pz40;
        int moved = dx * dx + dz * dz > 2.25;
        if (b->k40 && gas && !moved) {
            if (!q->stuck_cur) /* Ursache beim Beginn: 0 Wasser, 1 Hang, 2 Hindernis (Sonde), 3 sonst */
                q->stuck_cause[w->own.in_water ? 0 : fabs(b->terr_slope) >= 0.15 || lb_slope_here(t->x, t->z) >= 0.25 ? 1
                               : (w->own.probe[0] < 20.0 || w->own.probe[1] < 20.0 || w->own.probe[2] < 20.0) ? 2 : 3]++;
            if (!q->stuck_cur && g_cfg.loc_bots_diag && q->stuck_ev_log++ < 30u) { /* DIAG: Lage beim Festfahren (Spielstand, Zahlen) */
                int j2, nv = -1;
                double dv = 1e9;
                for (j2 = 0; j2 < 10; j2++) {
                    double ddx, ddz;
                    if (j2 == b->slot || !s_lb.trk[j2].have || !s_lb.trk[j2].alive) continue;
                    ddx = s_lb.trk[j2].x - t->x;
                    ddz = s_lb.trk[j2].z - t->z;
                    if (ddx * ddx + ddz * ddz < dv) { dv = ddx * ddx + ddz * ddz; nv = j2; }
                }
                HLOG_I("LOCBOT-DIAG: fest B%d k=%u pos=(%.0f,%.1f,%.0f) hang=%.2f/%.2f wasser=%d sonde=%.0f/%.0f/%.0f occ=%d naechster VT %d %.0f m "
                       "v=%.1f gang=%d gas=%d bremse=%d dreh=%d int=%d festphase=%d ziel=(%.0f,%.0f) weg=%d/%d fein=%d/%d f98=%08X",
                       b->slot, k, t->x, t->y, t->z, b->terr_slope, lb_slope_here(t->x, t->z), w->own.in_water, w->own.probe[0],
                       w->own.probe[1], w->own.probe[2], bot_occ_max(&s_map, t->x, t->z, 15.0), nv, sqrt(dv),
                       sqrt(t->vx * t->vx + t->vz * t->vz), (int)(in[8] & 0x0F) - 1, in[7], in[6], (int)(int8_t)in[9], b->st.intent,
                       b->st.unstuck_phase, b->st.goal.x, b->st.goal.z, b->st.path_i, b->st.path_n, b->st.fine_i, b->st.fine_n,
                       rd32(lb_vt(b->slot) + 0x98u));
                if (g_cfg.loc_bots_diag >= 1 && q->stuck_cur == 0u) { /* DIAG W690: was haelt den VT? Strahlen ringsum in 1,5/3/5 m Hoehe, 25 m */
                    lb_scan_t sc;
                    char ln[600];
                    int o = 0, d, hh, k2;
                    static const double k_h[3] = { 1.5, 3.0, 5.0 };
                    memset(&sc, 0, sizeof sc);
                    for (k2 = 0; k2 < 10; k2++) {
                        u32 ob = rd32(lb_vt(k2) + 0xCu);
                        if (ob) sc.vtobj[sc.nvt++] = (int)(int16_t)rd16(ob + 0x30u);
                    }
                    { u32 ob = rd32(lb_vt(b->slot) + 0xCu); sc.ign = ob ? (int)(int16_t)rd16(ob + 0x30u) : 0; }
                    __try {
                        for (d = 0; d < 8 && o < 560; d++) {
                            double a = d * (3.14159265358979 / 4.0), ex = t->x + sin(a) * 25.0, ez = t->z + cos(a) * 25.0;
                            o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %d:", d * 45);
                            for (hh = 0; hh < 3; hh++) {
                                double hx = 0.0, hz = 0.0, g0 = lb_ground_game(t->x, t->z), g1 = lb_ground_game(ex, ez);
                                int r = lb_hray(&sc, t->x, g0 + k_h[hh], t->z, ex, g1 + k_h[hh], ez, &hx, &hz);
                                u32 ob = rd32(LB_RAY_OBJ) & 0xFFFFu;
                                if (r) o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, "%s%.0f%s#%X", hh ? "/" : "",
                                                        sqrt((hx - t->x) * (hx - t->x) + (hz - t->z) * (hz - t->z)), r == 2 ? "v" : "", ob);
                                else o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, "%s-", hh ? "/" : "");
                            }
                        }
                    } __except (EXCEPTION_EXECUTE_HANDLER) {
                        o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " Ausnahme");
                    }
                    HLOG_I("LOCBOT-DIAG: festray B%d k=%u Gier %.2f (Richtung Grad: Abstand m je Hoehe 1,5/3/5, v = VT/durchlaessig, #Objekt)%s",
                           b->slot, k, w->own.hull_yaw, ln);
                }
            }
            q->stuck_cur += k - b->k40;
            q->stuck_total += k - b->k40;
            if (!turning) q->stuck_total2 += k - b->k40; /* W663: ohne Wenden mit vollem Hebel */
        } else {
            if (q->stuck_cur >= 100u) q->stuck_ev++;
            q->stuck_cur = 0;
        }
        if (q->stuck_cur > q->stuck_max) q->stuck_max = q->stuck_cur;
        b->px40 = (float)t->x;
        b->pz40 = (float)t->z;
        b->k40 = k ? k : 1u;
    }
    if (b->have_pos) {
        double dx = t->x - b->lx, dz = t->z - b->lz, d2 = dx * dx + dz * dz;
        if (d2 < 100.0) q->dist += sqrt(d2);
    }
    b->lx = (float)t->x;
    b->lz = (float)t->z;
    b->have_pos = 1;
}

static u32 lb_p95(void)
{
    u32 n = s_cost_n < LB_COST ? s_cost_n : LB_COST, i, j, t, a[LB_COST];
    if (!n) return 0;
    memcpy(a, s_cost, n * 4u);
    for (i = 1; i < n; i++) {
        t = a[i];
        for (j = i; j > 0 && a[j - 1] > t; j--) a[j] = a[j - 1];
        a[j] = t;
    }
    return a[(n * 95u) / 100u < n ? (n * 95u) / 100u : n - 1u];
}

static void lb_log(int final)
{
    int k, stuck = 0;
    u32 p95 = lb_p95(), mx = 0, i, n = s_cost_n < LB_COST ? s_cost_n : LB_COST;
    for (i = 0; i < n; i++)
        if (s_cost[i] > mx) mx = s_cost[i];
    if (g_cfg.loc_bots_diag && (final || rd32(LB_TICK) % 2400u == 0u)) lb_geolog(); /* DIAG W719 */
    for (k = 0; k < s_lb.n + (s_lb.pl_on ? 1 : 0); k++) {
        lb_bot_t *b = k < s_lb.n ? &s_lb.b[k] : &s_lb.pb;
        lb_kpi_t *q = &b->kpi;
        const bot_counters *c = &b->st.ctr;
        if (q->stuck_cur >= 400u) stuck++;
        HLOG_I("LOCBOT: %s B%d pl=%d s=%d vt=%d at=%d p=%d take=%u gen=%u rep=%u stall=%u run@%u alive=%u shots=%u/%u hits=%u dmg=%u "
               "kills=%u deaths=%u taken=%u rear=%u engd=%.0f lockfar=%u holdfire=%u evade=%u threat=%u dodgep=%u chaff=%u locks=%u flanks=%u "
               "reloc=%u sw=%u stuck=%u unstuck=%u stuckmax=%.1f stuckev=%u dist=%.0f ammo0=%.0f ammohalf=%.0f ammo=%.0f eject=%u used=%.0f",
               final ? "Ende" : "Stand", b->slot, k >= s_lb.n, b->side, b->vt, b->arche, b->prof, b->n_take, b->n_gen, b->n_rep,
               b->n_stall, b->t_run, q->alive_ticks, c->shots_main, c->shots_sub, q->hits, q->dmg, q->kills, q->deaths,
               q->hits_taken, q->hits_rear, q->eng_n ? q->eng_sum / q->eng_n : 0.0, q->lockfar, c->holds_fire, c->evades, c->threats, c->dodges_proj,
               c->chaff, c->locks, c->flanks, c->relocations, c->switches, c->stuck, c->unstuck, q->stuck_max * BOT_TICK_S,
               q->stuck_ev, q->dist, q->ammo0, q->half_set ? q->ammo_half : -1.0, q->ammo_now, c->ejects, q->ammo_used);
        {
            char cl[160];
            int o = 0, z;
            for (z = 1; z < BOT_WC_COUNT && o < 150; z++)
                if (q->cls_shots[z] || q->cls_hits[z]) o += _snprintf_s(cl + o, sizeof cl - (size_t)o, _TRUNCATE, " c%d=%u/%u", z, q->cls_shots[z], q->cls_hits[z]);
            cl[o > 0 ? o : 0] = 0;
            if (o > 0) HLOG_I("LOCBOT: Klassen B%d%s", b->slot, cl);
        }
        if (g_cfg.loc_bots_gearprobe) {
            int g;
            for (g = 0; g < 5; g++) {
                char ln[260];
                int o = 0, z;
                for (z = 0; z < 11; z++)
                    o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %.1f/%u", b->gp_n[g][z] ? b->gp_v[g][z] / b->gp_n[g][z] : 0.0, b->gp_n[g][z]);
                HLOG_I("LOCBOT: Gangprobe B%d vt=%d g%d (flach/auf.08/.2/.35/.5/.7/ab/w<3/w3-6/w6-10/w>10)%s", b->slot, b->vt, g + 1, ln);
            }
        }
        HLOG_I("LOCBOT: Feuer B%d halten sicht=%u freund=%u fernrohr=%u fahrt=%u energie=%u lock=%u lohnt=%u reichweite=%u treffer=%u flanke=%u arm=%u; "
               "Distanz Schuss/Treffer <200 %u/%u <400 %u/%u <700 %u/%u >=700 %u/%u; Zielfehler ohne Lock %u x %.3f rad (< 0,03: %u) mit Lock %u x %.3f rad (< 0,03: %u); Schuss/Treffer ohne Lock %u/%u mit Lock %u/%u; Nickfehler ohne Lock mittel %+.3f betrag %.3f rad; 53A=%u",
               b->slot, c->hold_why[0], c->hold_why[1], c->hold_why[2], c->hold_why[3], c->hold_why[4], c->hold_why[5], c->hold_why[6],
               c->hold_why[7], c->hold_why[8], c->hold_why[9], c->hold_why[BOT_HOLD_AIM], q->band_shots[0], q->band_hits[0], q->band_shots[1], q->band_hits[1],
               q->band_shots[2], q->band_hits[2], q->band_shots[3], q->band_hits[3], q->aimerr_n[0],
               q->aimerr_n[0] ? q->aimerr_sum[0] / q->aimerr_n[0] : 0.0, q->aimerr_ok[0], q->aimerr_n[1],
               q->aimerr_n[1] ? q->aimerr_sum[1] / q->aimerr_n[1] : 0.0, q->aimerr_ok[1], q->shots_lk[0], q->hits_lk[0], q->shots_lk[1], q->hits_lk[1],
               q->aimerr_n[0] ? q->pitch_sum / q->aimerr_n[0] : 0.0, q->aimerr_n[0] ? q->pitch_abs / q->aimerr_n[0] : 0.0, rd8(lb_vt(b->slot) + 0x53Au));
        /* W685: Feuerlage je Lebens-Tick (genau ein Grund je Tick, Summe = Ticks mit KI) */
        HLOG_I("LOCBOT: Lage B%d feuer=%u ziel0=%u reakt=%u salve=%u flanke=%u sicht=%u freund=%u fernrohr=%u fahrt=%u energie=%u lock=%u "
               "lohnt=%u reichweite=%u treffer=%u arm=%u leer=%u", b->slot, c->fstate[BOT_FS_FIRE], c->fstate[BOT_FS_NOTGT],
               c->fstate[BOT_FS_REACT], c->fstate[BOT_FS_BURST], c->fstate[BOT_HOLD_FLANK], c->fstate[BOT_HOLD_UNSEEN],
               c->fstate[BOT_HOLD_FRIEND], c->fstate[BOT_HOLD_SCOPE], c->fstate[BOT_HOLD_MOVING], c->fstate[BOT_HOLD_ENERGY],
               c->fstate[BOT_HOLD_NOLOCK], c->fstate[BOT_HOLD_WORTH], c->fstate[BOT_HOLD_RANGE], c->fstate[BOT_HOLD_PHIT],
               c->fstate[BOT_HOLD_AIM], c->fstate[BOT_FS_NOWPN]);
        HLOG_I("LOCBOT: Reichweite B%d Absicht idle/att/flank/cover/retr/esc/base/cont/arty/snipe/search %u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u "
               "Band <1,5/<3/>=3/<rmin %u/%u/%u/%u", b->slot, c->range_int[0], c->range_int[1], c->range_int[2], c->range_int[3],
               c->range_int[4], c->range_int[5], c->range_int[6], c->range_int[7], c->range_int[8], c->range_int[9], c->range_int[10],
               c->range_band[0], c->range_band[1], c->range_band[2], c->range_band[3]);
        HLOG_I("LOCBOT: FSS B%d an=%u Druecke=%u Schuss/Treffer ohne %u/%u mit %u/%u", b->slot, c->fss_ticks, c->fss_press,
               q->shots_fss[0], q->hits_fss[0], q->shots_fss[1], q->hits_fss[1]);
        /* W690: Ausweichen mit/ohne Bedrohung, Seitenwahl, Kontakt-Zeit, Befreiung, Schwaechen-Zielwahl */
        HLOG_I("LOCBOT: Ass B%d dodge=%u bedroht=%u blind=%u seite=%u blockiert=%u kontakt=%u befreien=%u schwaeche=%u parkwarte=%u parkraus=%u lenk=%u tempo=%u dodgeok=%u gespart=%u bedr_en=%u/%u halten=%u", b->slot,
               c->evades, c->dodges_proj, c->dodges_blind, c->dodge_swap, c->dodge_blocked, c->contact, c->stuck_ticks, c->weak_pick,
               c->park_wait, c->park_out, c->dodge_steer, c->dodge_speed, c->dodge_ok, c->dodge_saved, c->thr_en, c->thr_n, c->dodge_hold);
        /* W696: Kampf-Grundgeruest - Erstkontakt (Summe Ticks ab Loslaufen / Leben mit Kontakt), Lebens-Ticks danach, Drehen im Stand, Pendeln */
        HLOG_I("LOCBOT: Kern B%d erst=%u/%u nachk=%u kontakt=%u dreh=%u pendel=%u weave=%u arm=%u/%u front=%u armwhy=%u/%u/%u/%u rueckw=%u", b->slot,
               c->first_sum, c->first_n, c->post_contact, c->contact, c->spin, c->goal_osc, c->weave, c->arm_on, c->arm_n, c->front_ticks,
               c->arm_why[0], c->arm_why[1], c->arm_why[2], c->arm_why[3], c->face_rev); /* W719: rueckw = Ausrichtung im Kontakt */
        /* W723: Stellung - Taktik-Takte im Gefecht / Summe der Gegner mit Sicht auf mich, gewaehlte Stellung vor einem weiteren Gegner verdeckt,
         * Rueckzug-Takte in Deckung / ins Freie, Ausloeser Ueberzahl / Munition, Kreisen zur Flanke */
        HLOG_I("LOCBOT: Stellung B%d takte=%u sichtbar=%u verdeckt=%u rueckzug=%u/%u ueberzahl=%u muni=%u flanke=%u",
               b->slot, c->pos_n, c->pos_seen, c->pos_hid, c->ret_cover, c->ret_open, c->ret_outnum, c->ret_ammo, c->weave_flank);
        /* W691: Teamtaktik - Abzug-Ticks auf ein Ziel / davon Fokusziel / davon Kreuzfeuer, Zusammenhalt, Zielwahl Fokus/Schutz, Flanke mit Partner,
         * Geschosse ohne Schritt vorbei (Dodge-Oekonomie), Rolle */
        HLOG_I("LOCBOT: Team B%d feuer=%u fokus=%u kreuz=%u zus=%u fwahl=%u schutz=%u flankep=%u vorbei=%u rolle=%d ausstieg=%u/%u/%u/%u",
               b->slot, c->fire_ticks, c->focus_ticks, c->cross_ticks, c->cohes, c->team_pick, c->protect_pick, c->pair_flank, c->dodge_skip,
               b->st.team_role, c->eject_wreck, c->eject_kia, c->eject_tip, c->eject_stuck); /* W691: Ausstieg nach Zerstoerung/KIA/gekippt/fest */
        { /* W702: erhaltene Treffer je Lage, Paare Ticks/Treffer in der Reihenfolge der LB_SX_*-Abschnitte */
            char ln[640];
            int o = 0, z;
            for (z = 0; z < LB_SX_N && o < 620; z++)
                o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %u/%u", q->sx_t[z], q->sx_h[z]);
            HLOG_I("LOCBOT: Erhalten B%d (Abstand 5, Absicht %d, Tempo 4, Manoever 3, gelockt 2, Feuer 2, nah 4, Kontakt 2, Bit6 2, BLNC 2, Schuetze=Ziel 2; "
                   "Bit6 %u x, BLNC %u x)%s", b->slot, BOT_INT_COUNT, q->f6_n, q->f22_n, ln);
        }
        {   /* W702: Querbeschleunigung je Klasse - Ticks/BLNC-Flanken/Bit-6-Flanken */
            char ln[600];
            int o = 0, z;
            for (z = 0; z < LB_BAL_N && o < 580; z++)
                o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %u/%u/%u", q->bal_t[z], q->bal_on[z], q->bal_f6[z]);
            HLOG_I("LOCBOT: Balance B%d (Tempo <5/<10/<15/<20/<25/sonst m/s je Drehhebel <32/<64/<96/sonst: Ticks/BLNC/Bit6)%s", b->slot, ln);
        }
        {   /* W702: Kontakt - Anteile und je Waffenklasse Schuss-Ticks/verbrauchte Schuss */
            char ln[400];
            int o = 0, z;
            for (z = 1; z < BOT_WC_COUNT && o < 380; z++)
                if (q->ct_shots[z]) o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " c%d=%u/%.0f", z, q->ct_shots[z], q->ct_rounds[z]);
            ln[o > 0 ? o : 0] = 0;
            HLOG_I("LOCBOT: Neustart B%d bestaetigt=%u zeigerschritte=%u standby=%u ausgerueckt=%u kasse_leer=%u/%u", b->slot, b->rsp_picks,
                   b->rsp_steps, b->rsp_n, b->rsp_out, b->rsp_cash_ev, b->rsp_cash_ticks); /* W691: kasse_leer = Phasen/Ticks */
            /* W727 (#223/#224): Neustart-Gedaechtnis und Chaff je Ursache (Zaehler aus dem Bot-Zustand) */
            HLOG_I("LOCBOT: Neustartwahl B%d leben=%u frueh=%u gemieden=%u team=%u warten=%u wartezeit=%u start=%u/%u weg40=%u/%u", b->slot,
                   c->rsp_lives, c->rsp_early, c->rsp_avoid, c->rsp_team, c->rsp_hold, c->rsp_hold_ticks, c->rsp_start_sum, c->rsp_start_n,
                   c->rsp_d40_sum, c->rsp_d40_n);
            HLOG_I("LOCBOT: Chaff B%d gedrueckt=%u lenkwaffe=%u alarm=%u ungelenkt_unterlassen=%u", b->slot, c->chaff, c->chaff_proj,
                   c->chaff_alarm, c->chaff_unguided);
            HLOG_I("LOCBOT: Kontakt B%d ticks=%u abzug=%u lock=%u fss=%u band=%u/%u/%u/%u%s", b->slot, q->ct_ticks, q->ct_fire, q->ct_lock,
                   q->ct_fss, q->ct_band[0], q->ct_band[1], q->ct_band[2], q->ct_band[3], ln);
            HLOG_I("LOCBOT: Lockfeuer B%d locks=%u erster_schuss=%u x %.2f s ohne_schuss=%u kontakt_lock_ohne_abzug=%u kontakt_erster_schuss=%u x %.2f s kontakt_ohne_schuss=%u",
                   b->slot, q->lf_locks, q->lf_n, q->lf_n ? q->lf_sum * BOT_TICK_S / q->lf_n : 0.0, q->lf_lost, q->lf_nofire, q->lc_n,
                   q->lc_n ? q->lc_sum * BOT_TICK_S / q->lc_n : 0.0, q->lc_lost); /* W717 */
            if (q->ld_n) /* DIAG W717 */
                HLOG_I("LOCBOT: Lockdiag B%d n=%u kand=%u keiner=%u vorn=%u imkegel=%u ablage_waag=%.2f ablage_senk=%.2f vt414=%.2f kegel=%.4f rad abstand=%.0f m",
                       b->slot, q->ld_n, q->ld_cand, q->ld_none, q->ld_front, q->ld_in, q->ld_h / q->ld_n, q->ld_v / q->ld_n, q->ld_x / q->ld_n,
                       q->ld_ang / q->ld_n, q->ld_d / q->ld_n);
            if (b == &s_lb.pb && g_cfg.loc_bots_player == 7) HLOG_I("LOCBOT: Mensch B%d stand=%u", b->slot, b->human_ticks); /* DIAG W717 */
        }
        HLOG_I("LOCBOT: Gelaende B%d wat=%u went=%u watg=%u/%u/%u/%u/%u/%u watv=%.1f wdep=%.1f up=%u upg=%u/%u/%u/%u/%u/%u upv=%.1f dn=%u "
               "flatv=%.1f fest=%u festw=%u festh=%u festo=%u fests=%u fest2=%u dep=%u depsum=%.1f depmax=%.1f depfail=%u depopen=%.1f",
               b->slot, q->wat_ticks, q->wat_entries, q->wat_gear[0], q->wat_gear[1], q->wat_gear[2], q->wat_gear[3], q->wat_gear[4],
               q->wat_gear[5], q->wat_ticks ? q->wat_v / q->wat_ticks : 0.0, q->wat_depth_max, q->up_ticks, q->up_gear[0], q->up_gear[1],
               q->up_gear[2], q->up_gear[3], q->up_gear[4], q->up_gear[5], q->up_ticks ? q->up_v / q->up_ticks : 0.0, q->dn_ticks,
               q->flat_ticks ? q->flat_v / q->flat_ticks : 0.0, q->stuck_total, q->stuck_cause[0], q->stuck_cause[1], q->stuck_cause[2],
               q->stuck_cause[3], q->stuck_total2, q->dep_n, q->dep_sum * BOT_TICK_S, q->dep_max * BOT_TICK_S, q->dep_fail,
               q->dep_open ? (s_lb.trk_tick - q->dep_k) * BOT_TICK_S : 0.0);
    }
    if (g_cfg.loc_bots_diag && s_lb.me >= 0 && s_lb.me < 10)
        HLOG_I("LOCBOT-DIAG: Spieler pos=(%.0f,%.1f,%.0f) lebt=%d lp=%d f98=%08X c0=%u cp=%u rest=%d dauer=%d", s_lb.trk[s_lb.me].x, s_lb.trk[s_lb.me].y,
               s_lb.trk[s_lb.me].z, s_lb.trk[s_lb.me].alive, s_lb.trk[s_lb.me].hp, rd32(lb_vt(s_lb.me) + 0x98u),
               rd32(lb_vt(s_lb.me) + 0xC0u), rd8(lb_cp(s_lb.me) + 0xCu), (int)rd32(LB_LEFT), (int)rd32(LB_DUR));
    for (k = 0; g_cfg.loc_bots_diag && k < s_lb.n; k++) { /* DIAG: Zustand der KI und Lage (Spielstand, keine Eingaben) */
        const lb_bot_t *b = &s_lb.b[k];
        const lb_trk_t *t = &s_lb.trk[b->slot];
        double gh = -1.0;
        int gi = s_map.h_cell > 0.0 ? (int)(t->x / s_map.h_cell + 0.5) : -1, gj = s_map.h_cell > 0.0 ? (int)(t->z / s_map.h_cell + 0.5) : -1;
        if ((s_map.valid & BOT_M_HEIGHT) && gi >= 0 && gj >= 0 && gi < s_map.hw && gj < s_map.hh) gh = s_map.height[gj * s_map.hw + gi];
        HLOG_I("LOCBOT-DIAG: B%d int=%d tgt=%d pos=(%.0f,%.1f,%.0f) raster=%.1f v=(%.1f,%.1f) gier=%.2f ziel=(%.0f,%.0f) weg=%d/%d "
               "bekannt=%03X sicht=%03X start=%d festphase=%d lern=%d", b->slot, b->st.intent, b->st.target, t->x, t->y, t->z, gh, t->vx,
               t->vz, (double)rdf(rd32(lb_vt(b->slot) + 0xCu) + 0x1Cu), b->st.goal.x, b->st.goal.z, b->st.path_i, b->st.path_n,
               b->st.known, b->st.seen, b->st.start_phase, b->st.unstuck_phase, b->st.learn_n);
    }
    if (g_cfg.loc_bots_waterstat) {
        int vt;
        for (vt = 0; vt < 64; vt++) {
            int bn, any = 0;
            char ln[200];
            int o = 0;
            for (bn = 0; bn < 6; bn++) any |= (s_wstat[vt][bn][0] | s_wstat[vt][bn][1] | s_wstat[vt][bn][2]) != 0;
            if (!any) continue;
            for (bn = 0; bn < 6; bn++)
                o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %u/%u/%u", s_wstat[vt][bn][0], s_wstat[vt][bn][1], s_wstat[vt][bn][2]);
            HLOG_I("LOCBOT: Wasserstat VT%d (faehrt/steht/langsam je <2/<4/<6/<8/<10/>=10 m)%s", vt, ln);
        }
    }
    HLOG_I("LOCBOT: Spieler treffer=%u schaden=%u abschuesse=%u; Kosten p95 %.1f us max %.1f us (n=%u)", s_lb.player_hits,
           s_lb.player_dmg, s_lb.player_deaths, p95 / 1000.0, mx / 1000.0, n);
    InterlockedExchange(&s_hud_p95, (LONG)p95);
    InterlockedExchange(&s_hud_stuck, stuck);
}

uint32_t __cdecl loc_bot_take(uint32_t i, uint32_t pout)
{
    u32 k = *(volatile const uint16_t *)(uintptr_t)(LB_TAKENW + i * 2u), tick = rd32(LB_TICK);
    lb_bot_t *b = lb_find((int)i);
    lb_fr_t *f;
    if (!b) { *(volatile u32 *)(uintptr_t)pout = 0; return 0; }
    f = &b->cache[k % LB_CACHE];
    if (f->idx != k + 1u) { /* neu: genau einmal je (Platz, Entnahme-Index) */
        uint8_t sy;
        u32 fl;
        if (!lb_own_sync(&sy)) {
            b->n_stall++;
            *(volatile u32 *)(uintptr_t)pout = 0;
            return 0;
        }
        if (!s_lb.map_ok && !s_lb.trk_have) lb_map_init();
        lb_track(tick);
        fl = rd32(LB_MASK) & 0x3FFu;
        if (rd32(lb_vt(b->slot) + 0x98u) & LB_OUT) fl &= ~(1u << b->slot); /* wie FUN_0001D010 */
        f->hdr[0] = 1;
        f->hdr[1] = sy;
        f->hdr[2] = f->hdr[3] = 0;
        memcpy(f->hdr + 4, &fl, 4);
        if (!lb_standby(b, k, f->in)) {
            if (s_lb.map_ok && b->inited) {
                LARGE_INTEGER t0, t1;
                bot_cmd cmd;
                QueryPerformanceCounter(&t0);
                lb_world(b, &s_world);
                bot_think(&b->st, &s_world, &s_map, (int64_t)k, &cmd);
                QueryPerformanceCounter(&t1);
                memcpy(f->in, cmd.b, 14);
                if (g_cfg.loc_bots_diag >= 2 && ((k % 20u) == 0u || g_cfg.loc_bots_diag >= 3)) /* DIAG W668: Pruefsummen je Weltteil (Zwei-Client-Vergleich; 3 = jeden Tick) */
                    HLOG_I("LOCBOT-WH k=%u t=%u B%d vt=%08X own=%08X proj=%08X/%d base=%08X st=%08X in=%08X", k, tick, b->slot,
                           lb_fnv(s_world.vt, sizeof s_world.vt), lb_fnv(&s_world.own, sizeof s_world.own),
                           lb_fnv(s_world.proj, sizeof s_world.proj), s_world.n_proj, lb_fnv(s_world.base, sizeof s_world.base),
                           lb_fnv(&b->st, sizeof b->st), lb_fnv(f->in, 14));
                if (g_cfg.loc_bots_diag >= 3) { /* DIAG W668: eigener VT feldweise (welches Feld weicht zwischen Clients ab) */
                    const bot_own *ow = &s_world.own;
                    HLOG_I("LOCBOT-WO k=%u B%d pitch=%04X en=%04X ws=%04X act=%d/%d ch=%d lk=%d lc=%d lb=%04X ma=%d md=%04X la=%d pr=%04X "
                           "wz=%d%d%d fu=%04X sc=%d cp=%04X", k, b->slot, lb_fnv(&ow->aim_pitch, 8) & 0xFFFFu,
                           (lb_fnv(&ow->energy, 8) ^ lb_fnv(&ow->energy_max, 8)) & 0xFFFFu, lb_fnv(ow->slot, sizeof ow->slot) & 0xFFFFu,
                           ow->active_main, ow->active_sub, ow->chaff, ow->lock_target, ow->lock_cand, ow->locked_by,
                           ow->missile_alarm, lb_fnv(&ow->missile_dist, 8) & 0xFFFFu, ow->last_attacker,
                           lb_fnv(ow->probe, sizeof ow->probe) & 0xFFFFu, ow->in_water, ow->out_of_zone, ow->on_fire,
                           lb_fnv(&ow->fuel, 8) & 0xFFFFu, ow->scope, lb_fnv(&ow->cockpit, sizeof ow->cockpit) & 0xFFFFu);
                }
                if (g_cfg.loc_bots_diag >= 2 && ((k % 20u) == 0u || g_cfg.loc_bots_diag >= 3) && b == &s_lb.b[0]) { /* DIAG W668: je Platz Lage/Gier/Rest */
                    char ln[400];
                    int o = 0, j;
                    for (j = 0; j < BOT_MAX_VT && o < 380; j++) {
                        const bot_vt *v = &s_world.vt[j];
                        o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %d:%04X.%04X.%04X.%04X", j,
                                         lb_fnv(&v->pos, sizeof v->pos) & 0xFFFFu, lb_fnv(&v->vel, sizeof v->vel) & 0xFFFFu,
                                         (lb_fnv(&v->hull_yaw, sizeof v->hull_yaw) ^ lb_fnv(&v->aim_yaw, sizeof v->aim_yaw)) & 0xFFFFu,
                                         (lb_fnv(&v->hp, sizeof v->hp) ^ (u32)v->firing * 7919u ^ (u32)v->fired_weapon * 104729u ^
                                          (u32)v->alive * 31u ^ (u32)v->present) & 0xFFFFu);
                    }
                    HLOG_I("LOCBOT-WV k=%u%s", k, ln);
                }
                if (g_cfg.loc_bots_dodgeprobe && b->t_run && k >= b->t_run + 200u) { /* DIAG W690 nur Solo-Labor: Seitenschritt-Probe */
                    static const int k_hold[12] = { 1, 2, 3, 4, 6, 8, 10, 13, 16, 20, 25, 30 };
                    u32 r = k - (b->t_run + 200u), trial = r / 240u, ph = r % 240u;
                    const bot_own *ow = &s_world.own;
                    memset(f->in, 0, 14);
                    f->in[3] = cmd.b[3];
                    f->in[4] = cmd.b[4];
                    f->in[8] = 1;   /* Leerlauf */
                    f->in[6] = 255; /* Bremse */
                    if (trial < 12u) {
                        int hold = k_hold[trial], dir = (trial & 1u) ? -1 : 1;
                        if (ph == 80u) { b->dp_x = ow->pos.x; b->dp_z = ow->pos.z; b->dp_yaw = ow->hull_yaw; b->dp_e0 = ow->energy; b->dp_emin = ow->energy; b->dp_move = 0; }
                        if (ph >= 80u && ow->energy < b->dp_emin) b->dp_emin = ow->energy;
                        if (ph > 80u && sqrt(ow->vel.x * ow->vel.x + ow->vel.z * ow->vel.z) > 1.0) b->dp_move = ph - 80u;
                        if (ph >= 80u && ph < 80u + (u32)hold) { f->in[6] = 0; f->in[5] = 255; f->in[9] = (uint8_t)(int8_t)(dir * 127); }
                        if (ph == 230u) {
                            double dx = ow->pos.x - b->dp_x, dz = ow->pos.z - b->dp_z;
                            double lat = dx * cos(b->dp_yaw) - dz * sin(b->dp_yaw);
                            HLOG_I("LOCBOT: Dodgeprobe B%d vt=%d halten=%d Richtung=%+d weg=%.1f quer=%+.1f Energie %.2f -> %.2f (min %.2f, max %.2f) Bewegung bis %u Ticks",
                                   b->slot, b->vt, hold, dir, sqrt(dx * dx + dz * dz), lat, b->dp_e0, ow->energy, b->dp_emin, ow->energy_max, b->dp_move);
                        }
                    }
                }
                if (g_cfg.loc_bots_gearprobe && (f->in[8] & 0x0Fu) >= 2u) { /* DIAG nur Solo-Labor: Gang erzwingen, Vollgas */
                    int g = (int)((k / 400u + (u32)b->slot) % 5u);
                    f->in[8] = (uint8_t)((f->in[8] & 0xF0u) | (uint8_t)(g + 2));
                    f->in[6] = 0;
                    f->in[7] = 255;
                }
                if (!s_qpf.QuadPart) QueryPerformanceFrequency(&s_qpf);
                s_cost[s_cost_n++ % LB_COST] = (u32)((t1.QuadPart - t0.QuadPart) * 1000000000 / (s_qpf.QuadPart ? s_qpf.QuadPart : 1));
                if (!b->t_run && s_world.own.cockpit.running) b->t_run = k + 1u;
                if ((g_cfg.loc_bots_trace == b->slot + 1 || (g_cfg.loc_bots_trace < 0 && (k < 2400u || (k % 40u) == 0u))) && b->t_run && (k % 5u) == 0u) { /* DIAG W690 nur Labor: Fahrspur eines Bots (W696: < 0 alle Bots, erste 120 s; W698: danach alle 2 s) */
                    const bot_state *st = &b->st;
                    bot_vec3 wp = st->goal;
                    if (st->path_n > st->path_i && st->path_rg) { wp.x = st->path[st->path_i][0]; wp.z = st->path[st->path_i][1]; } /* W698: Bereichspunkt (m) */
                    else if (st->path_n > st->path_i) { wp.x = s_map.n_x0 + (st->path[st->path_i][0] + 0.5) * s_map.n_cell; wp.z = s_map.n_z0 + (st->path[st->path_i][1] + 0.5) * s_map.n_cell; }
                    HLOG_I("LOCBOT-TRACE B%d k=%u pos=(%.1f,%.1f) gier=%.2f v=(%.1f,%.1f) gang=%d gas=%d bremse=%d dreh=%d int=%d fest=%d "
                           "weg=%d/%d wp=(%.0f,%.0f) fein=%d/%d fwp=(%d,%d) ausw=%d/%d park=%d vorf=%d lenk=%d dodge=%d ziel=(%.0f,%.0f) wf=%.2f wh=%.2f wv=%.1f y=%.1f",
                           b->slot, k, s_world.own.pos.x, s_world.own.pos.z, s_world.own.hull_yaw, s_world.own.vel.x, s_world.own.vel.z,
                           (int)(f->in[8] & 0x0F) - 1, f->in[7], f->in[6], (int)(int8_t)f->in[9], st->intent, st->unstuck_phase,
                           st->path_i, st->path_n, wp.x, wp.z, st->fine_i, st->fine_n,
                           st->fine_n > st->fine_i ? st->fine_wp[st->fine_i][0] : 0, st->fine_n > st->fine_i ? st->fine_wp[st->fine_i][1] : 0,
                           st->avoid_side, st->avoid_until > (int)k ? st->avoid_until - (int)k : 0, st->park_since, st->yield_since,
                           st->steer_until > (int)k, st->evade_until > (int)k, st->goal.x, st->goal.z, st->dbg_face, st->dbg_head, st->dbg_speed, s_world.own.pos.y);
                }
                lb_kpi(b, &s_world, f->in, k);
                if (b == &s_lb.b[0] && (k % 200u) == 0u) lb_probe(k); /* W698 DIAG */
            } else {
                memset(f->in, 0, 14);
                f->in[8] = 1;
            }
        }
        f->idx = k + 1u;
        b->n_gen++;
    } else {
        b->n_rep++;
    }
    if (g_cfg.loc_bots_view > 0 && (g_cfg.loc_bots_view_slot > 0 ? b->slot == g_cfg.loc_bots_view_slot : b == &s_lb.b[0]) &&
        k + 1u == (u32)g_cfg.loc_bots_view) { /* DIAG nur Solo-Labor (W663: Platz waehlbar) */
        *(volatile u32 *)(uintptr_t)0x306BB8u = (u32)b->slot; /* Ansichtswunsch: FUN_00020FA0 schaltet die Ansicht um (W660) */
        HLOG_I("LOCBOT: DIAG Ansicht auf Platz %d (loc_bots_view=%d)", b->slot, g_cfg.loc_bots_view);
    }
    b->n_take++;
    *(volatile uint16_t *)(uintptr_t)(LB_TAKENW + i * 2u) += 1; /* wie das Original */
    *(volatile u32 *)(uintptr_t)pout = (u32)(uintptr_t)f->hdr;
    return (u32)(uintptr_t)f->in;
}

int loc_bot_player_is(uint32_t i)
{
    return s_lb.active && s_lb.pl_on && (int)i == s_lb.pb.slot;
}

/* DIAG W717 Testfolge "Mensch" (nur Solo-Labor, loc_bots_player=7; Nutzer 4.12.: "frontal heran, stehen, leicht drehen, schiessen"):
 * die Referenz-KI faehrt heran und zielt; sobald ein Gegner sichtbar naeher als loc_bots_human_m steht, bleibt der VT stehen (Bremse,
 * kein Seitenschritt), dreht leicht hin und her (Drehhebel +-30 im 3-s-Takt), haelt den Abzug der Hauptwaffe (Lock/FSS wie die Referenz-KI). Zeile
 * LOCBOT: Mensch zaehlt die Ticks im Stand. */
static void lb_human_test(lb_bot_t *b, bot_cmd *cmd, u32 k)
{
    const bot_state *s = &b->st;
    double bd = (double)g_cfg.loc_bots_human_m;
    int i, best = -1;
    for (i = 0; i < BOT_MAX_VT; i++) {
        double dx, dz, d;
        if (!((s->seen >> i) & 1u)) continue;
        dx = s_world.vt[i].pos.x - s_world.own.pos.x;
        dz = s_world.vt[i].pos.z - s_world.own.pos.z;
        d = sqrt(dx * dx + dz * dz);
        if (d < bd) { bd = d; best = i; }
    }
    if (best < 0) return;
    bot_cmd_set_pedals(cmd, 0, 255, 0);
    bot_cmd_set_turn(cmd, ((k / 60u) & 1u) ? 30 : -30);
    bot_cmd_set_button(cmd, BOT_BTN_FIRE_MAIN, 1);
    b->human_ticks++;
}

uint32_t loc_bot_player_take(uint32_t i, uint32_t in)
{
    lb_bot_t *b = &s_lb.pb;
    u32 k = (*(volatile const uint16_t *)(uintptr_t)(LB_TAKENW + i * 2u) - 1u) & 0xFFFFu, tick = rd32(LB_TICK);
    lb_fr_t *f = &b->cache[k % LB_CACHE];
    if (f->idx != k + 1u) {
        if (!s_lb.map_ok && !s_lb.trk_have) lb_map_init();
        lb_track(tick);
        if (!lb_standby(b, k, f->in)) {
            if (s_lb.map_ok && b->inited) {
                bot_cmd cmd;
                lb_world(b, &s_world);
                bot_think(&b->st, &s_world, &s_map, (int64_t)k, &cmd);
                if (g_cfg.loc_bots_player == 7 && s_world.own.cockpit.running) lb_human_test(b, &cmd, k);
                memcpy(f->in, cmd.b, 14);
                if (g_cfg.loc_bots_player == 1 && s_world.own.cockpit.running) { /* nur stehen: Schalter bleiben, sonst nichts */
                    uint8_t b3 = f->in[3], b4 = f->in[4];
                    memset(f->in, 0, 14);
                    f->in[3] = b3;
                    f->in[4] = b4;
                    f->in[8] = 1;
                }
                if (!b->t_run && s_world.own.cockpit.running) b->t_run = k + 1u;
                lb_kpi(b, &s_world, f->in, k);
            } else {
                memcpy(f->in, (const void *)(uintptr_t)in, 14);
            }
        }
        f->idx = k + 1u;
        b->n_gen++;
    } else {
        b->n_rep++;
    }
    b->n_take++;
    return (u32)(uintptr_t)f->in;
}

int loc_bot_hud(int *n, double *p95_us, int *stuck)
{
    int c = (int)s_hud_n;
    if (c <= 0) return 0;
    if (n) *n = c;
    if (p95_us) *p95_us = (double)s_hud_p95 / 1000.0;
    if (stuck) *stuck = (int)s_hud_stuck;
    return 1;
}

/* W711 BOT-UX: Bots der Liste des Matches, die beim Missionsstart einen Platz bekaemen (gleiche Belegung wie
 * lb_prepare: Menschen = eigener/verbundener/belegter Platz, lbr_assign relativ zum Host), je Seite aus eigener Sicht.
 * Fuer die Teilnehmerpruefung bei BEGIN und in der Lobby (loc_solo.c). Nur Lobby (vor der Mission), Spiel-Thread. */
int loc_bot_seats(int *mine, int *other)
{
    loc_bot_seat st[LBR_MAX];
    int pside = 0, k, m = 0, o = 0, n = loc_bot_seat_list(st, LBR_MAX, &pside);
    for (k = 0; k < n; k++) {
        if (st[k].side == pside) m++;
        else o++;
    }
    if (mine) *mine = m;
    if (other) *other = o;
    return n;
}

/* Menschen der Lobby wie lb_prepare: occ[i] = Seite des eigenen/verbundenen/belegten Platzes i, -1 frei; *pside = eigene
 * Seite (Pilot+0x24). 0 = kein Lobbyzustand. Spiel-Thread. */
static int lb_lobby_occ(int occ[10], int *pside)
{
    int me = (int)rd32(LB_ME), i;
    u32 P = rd32(LB_PEERS), op = rd32(LB_OWNPILOT);
    if (!P || !op || me < 0 || me > 9) return 0;
    *pside = (int)(rd8(op + 0x24u) & 1u);
    for (i = 0; i <= 9; i++)
        occ[i] = (i == me || ((fni_t)(uintptr_t)LB_FN_CONN)(i) || ((fni_t)(uintptr_t)LB_FN_OCC)(i))
                     ? (int)(rd8(P + 0x4Cu + (u32)i * 0x300u + 0x24u) & 1u) : -1;
    return 1;
}

/* W715 BOT-OVERLAY-UX: Menschen je Seite (relativ zum Host) + Battle Royal fuer das Bot-Panel (Render-Thread). Das
 * Spiel-Thread-Zeichnen der Lobby-Liste (loc_botlobby.c) legt den Stand je Bild ab; das Panel liest nur diesen. */
static volatile LONG s_lh_ally = -1, s_lh_enemy, s_lh_br;
static volatile DWORD s_lh_ms;
void loc_bot_lobby_note(void)
{
    int occ[10], pside = 0, hs, i, a = 0, e = 0;
    if (!loc_bot_syslink() || !lb_lobby_occ(occ, &pside)) return;
    hs = lbr_host_side(occ, pside);
    for (i = 0; i < 10; i++) {
        if (occ[i] < 0) continue;
        if ((occ[i] & 1) == hs) a++;
        else e++;
    }
    InterlockedExchange(&s_lh_enemy, e);
    InterlockedExchange(&s_lh_br, rd32(LB_GMODE) == 1u);
    InterlockedExchange(&s_lh_ally, a);
    InterlockedExchange((volatile LONG *)&s_lh_ms, (LONG)GetTickCount());
}

int loc_bot_lobby_humans(int *ally, int *enemy, int *br)
{
    LONG a = s_lh_ally;
    int fresh = a >= 0 && GetTickCount() - s_lh_ms < 1500u;
    if (ally) *ally = fresh ? (int)a : 1; /* ohne Stand: nur man selbst */
    if (enemy) *enemy = fresh ? (int)s_lh_enemy : 0;
    if (br) *br = fresh ? (int)s_lh_br : 0;
    return fresh;
}

/* W710 BOT-LOBBYLIST: Belegung je Bot (wie loc_bot_seats/lb_prepare) fuer die Bot-Zeilen der Lobby-Liste. */
int loc_bot_seat_list(loc_bot_seat *out, int cap, int *own_side)
{
    int pside = 0, e, n = 0, occ[10], aslot[LBR_MAX], aside[LBR_MAX];
    lbr_roster ros;
    if (own_side) *own_side = 0;
    if (!out || cap <= 0 || !loc_bot_syslink() || !loc_rb_input_hooked()) return 0;
    if (loc_rule_bots_get(&ros, NULL, NULL) || ros.n <= 0) return 0; /* in der Mission bzw. ohne Bots: nichts */
    if (!lb_lobby_occ(occ, &pside)) return 0;
    lbr_assign(&ros, occ, lbr_host_side(occ, pside), rd32(LB_GMODE) == 1u, aslot, aside);
    if (own_side) *own_side = pside;
    for (e = 0; e < ros.n && n < cap; e++) {
        if (aslot[e] < 0) continue;
        out[n].idx = e;
        out[n].slot = aslot[e];
        out[n].side = aside[e];
        out[n].skill = ros.b[e].skill;
        n++;
    }
    return n;
}

/* ---- Installation ---- */
static int lb_put(u32 va, const uint8_t *expect, void *target)
{
    uint8_t *p = (uint8_t *)(uintptr_t)va;
    intptr_t rel = (uint8_t *)target - (p + 5);
    DWORD old;
    if (memcmp(p, expect, 5) != 0) return 0;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    p[0] = 0xE8;
    memcpy(p + 1, &rel, 4);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return 1;
}

void loc_bot_install(void)
{
    static const uint8_t k_fiche[5] = {0xE8, 0x65, 0x34, 0xFF, 0xFF}; /* call 0x4FA80 */
    static const uint8_t k_mask[5] = {0xE8, 0xED, 0x47, 0xFF, 0xFF};  /* call 0x50E10 */
    static const uint8_t k_occ1[5] = {0xE8, 0x34, 0x7F, 0xF2, 0xFF};  /* call 0x4F5A0 */
    static const uint8_t k_occ2[5] = {0xE8, 0x1A, 0x7E, 0xF2, 0xFF};  /* call 0x4F5A0 */
    if (s_inst) return;
    if (g_cfg.loc_rb_input <= 0) {
        HLOG_I("LOCBOT: aus (Eingabeschicht fehlt: loc_rb_input=0 bzw. loc_net_mode=lockstep) - Original laeuft weiter");
        return;
    }
    if (memcmp((const void *)(uintptr_t)LB_VA_FICHE, k_fiche, 5) || memcmp((const void *)(uintptr_t)LB_VA_MASK, k_mask, 5) ||
        memcmp((const void *)(uintptr_t)LB_VA_OCC1, k_occ1, 5) || memcmp((const void *)(uintptr_t)LB_VA_OCC2, k_occ2, 5)) {
        HLOG_W("LOCBYTES LOCBOT @0x%X/0x%X/0x%X/0x%X: Byte-Mismatch - Bots aus", LB_VA_FICHE, LB_VA_MASK, LB_VA_OCC1, LB_VA_OCC2);
        return;
    }
    lb_put(LB_VA_FICHE, k_fiche, (void *)lb_fiche_call);
    lb_put(LB_VA_MASK, k_mask, (void *)lb_mask_call);
    lb_put(LB_VA_OCC1, k_occ1, (void *)lb_occ_call);
    lb_put(LB_VA_OCC2, k_occ2, (void *)lb_occ_call);
    s_inst = 1;
    HLOG_I("LOCBOT: Bots bereit (KI %08X, Missionsstart @0x%X/@0x%X, Conquest @0x%X/@0x%X) - Gegner %d, Verbuendete %d, "
           "Profil %d, Seed %08X; nur System Link im Lockstep",
           bot_version(bot_profile_builtin(g_cfg.loc_bots_skill < 0 ? 0 : g_cfg.loc_bots_skill > BOT_PROFILE_GODLIKE ? BOT_PROFILE_GODLIKE : g_cfg.loc_bots_skill)),
           LB_VA_FICHE, LB_VA_MASK, LB_VA_OCC1, LB_VA_OCC2, g_cfg.loc_bots_enemies, g_cfg.loc_bots_allies, g_cfg.loc_bots_skill,
           g_cfg.loc_bots_seed);
}
