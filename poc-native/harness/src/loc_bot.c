/* loc_bot.c - W662 BOT-SOLO: Anbindung der eigenen Bot-KI (harness/src/bot/) an Line of Contact 1.0.
 *
 * Schalter loc_bots (Standard 0, Experimental): Gegner-/Verbuendeten-Bots im System Link (W711: fuer Spieler nur ueber das
 * Bot-Overlay der Lobby, offline/LAN und ueber steelnet; der Schalter bleibt fuer Labor/Tests; W836 KAMP-K30: auch in
 * Xbox-Live-Sitzungen des Hosts, Kampagne mit Auffuellen auf 3 gegen 3, loc_rulenet.c). Ansatz A (KONZEPT_LOC_BOTS §2): jeder Rechner rechnet alle Bots selbst,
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
 *   Je Entnahme (Lockstep-Haken loc_lshook.c): bot_world aus dem Spielstand am Tickanfang (Konvention KONZEPT §3.1, Spiel-
 *     Gier ist schon die des Weltbilds, cm -> m), dann bot_think genau einmal je (Platz, Entnahme-Index); Stau ->
 *     gespeicherter Satz. STANDBY (Basiswahl, Ausruecken) bedient loc_bot.c selbst (Spielablauf, keine KI).
 *   W731 BOT-COMMS: vor dem ersten bot_think eines Spielticks einmal bot_squad_tick (COMM-Befehle der Menschen an verbuendete Bots) aus
 *     dem Satzpuffer des zuletzt verrechneten Ticks (alle Rechner gleich); Rueckmeldung als Einblendung nur beim befehlenden Spieler.
 * Jede Spielstelle per Bytevergleich; Abweichung -> LOCBYTES LOCBOT ... Bots aus, Original laeuft weiter.
 * Logs nur Zahlen (LOCBOT), keine Saetze/Eingaben. Bot-Zustaende: Bloecke ohne Zeiger. */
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
#include "sb_lang.h"      /* W731: Rueckmeldetexte */
#include "notify.h"       /* W802 BOT-NOTIFY (#238): Rueckmeldungen und Team-Info als Benachrichtigung (W787) */
#include "loc_botnotify_rule.h" /* W802: wer sieht welche Meldung (reine Regel, Selbsttest S67) */
#include "loc_chat.h"     /* W802: lch_name_clean (Pilotname fuer die Anzeige) */
#include "loc_gnd.h"      /* W854: DIAG/TEST Einsink-Wirkung */

typedef uint32_t u32;

#include "loc_lshook.h" /* W887: Entnahme-Haken @0x4E920 (loc_ls_hooked) */
#include "loc_campext.h" /* W958: lce_capture_filter, lbr_vt_faction */

/* ---- LoC 1.0 (Dekompilat w245_decall.txt, LOC_BOT.md) ---- */
#define LB_VA_FICHE 0x5C616u   /* call 0x4FA80 */
#define LB_VA_MASK 0x5C61Eu    /* call 0x50E10 */
#define LB_VA_OCC1 0x127667u   /* call 0x4F5A0 */
#define LB_VA_OCC2 0x127781u   /* call 0x4F5A0 */
#define LB_FN_FICHE 0x4FA80u
#define LB_FN_MASK 0x50E10u
#define LB_FN_OCC 0x4F5A0u     /* Platz belegt (Adresse in PEERS+0, 36 B != 0) */
/* W958 Nachtrag 2: Beuteliste der Kampagne am Missionsende (FUN_000F3010, nur Modus 0); Aufrufe in FUN_000F3C00 und
 * FUN_00127570. Danach entfernt lb_capture_call die Eintraege von Bot-Plaetzen (lce_capture_filter). */
#define LB_VA_CAP1 0xF3C16u    /* call 0xF3010 */
#define LB_VA_CAP2 0x12758Eu   /* call 0xF3010 */
#define LB_FN_CAP 0xF3010u
#define LB_CAP_PTR 0x278BB0u   /* *: Missionsende-Block, +0x620 Beuteliste (300 x 8 B), +0xF80 Zaehler */
#define LB_FN_CONN 0x4F7F0u    /* Platz verbunden ([[0x3116AC]+16i] Bit 0) */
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
#define LB_FIXED 0x281140u     /* W803: je VT-Typ Zeiger auf 6 Slot-Sperren (1 = fest, FUN_00065060) */
#define LB_FACTORY 0x2810B0u   /* W803: je VT-Typ Zeiger auf die Werks-Ausruestung (3 Haupt, 3 Neben; FUN_00127050) */
#define LB_WDEF_MAIN 0x2777C0u /* W803: Filter der Ausruestung (FUN_000CFC10): Haupt [0x277960][[0x2777C0+4w]+4]+0xB Bit 0x10 */
#define LB_WDEF_MAIN2 0x277960u
#define LB_WDEF_SUB 0x277AD0u  /*        Neben [0x277CD8][[0x277AD0+4w]+4]+0xB Bit 0x10 */
#define LB_WDEF_SUB2 0x277CD8u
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
#define LB_CTC_HOME 0x30699Cu  /* W890: CTC-Heimatbasis Seite 0/1 (Basisindex, FUN_00013150) */
#define LB_STATE 0x10000000u   /* VT+0x98 Bit 28 STANDBY */
#define LB_OUT 0x80000u        /* VT+0x98 Bit 19 raus */
/* W668 Geschossliste (LoC 1.0, Aktualisierung FUN_000CDD90): Kopf; je Eintrag +4 Flags (Bit 0 aktiv), +0x5C Abschusspunkt, +0x28 Ziel-Platz (u16,
 * 0xFFFF keiner), +0x80 Lage im vorigen Spieltick / +0xB0 jetzt (f32 cm), +0x154 Schuetze (VT, +0x92 Platz), +0x16C Flugstrecke
 * (cm), +0x1B4 naechster Eintrag. Ein Spieltick = ein Bot-Tick (50 ms; Lauf P3M2: +0x16C waechst je Tick um |+0xB0 - +0x80|). */
/* W731: Satzpuffer des Spiels (FUN_0001D4C0): je (Puffer, Platz) 14 B ab LB_CMDBUF + (Puffer * 10 + Platz) * 14 (@0x1D527 schreibt in
 * Puffer cur ^ 1); sind alle Plaetze entnommen, wird cur = [LB_CMDCUR] ^= 1 (@0x1D764) und verrechnet. Waehrend der Entnahme des naechsten
 * Ticks haelt Puffer cur also die Saetze des zuletzt verrechneten Ticks - auf allen Rechnern gleich, unabhaengig von der Entnahme-Reihenfolge. */
#define LB_CMDBUF 0x2C9A00u
#define LB_CMDCUR 0x3067D0u
#define LB_PROJ_HEAD 0x6D0CD8u
#define LB_PROJ_MAX 96

/* Knopf-Bits im Satz (LOC_BOT.md §3) fuer den STANDBY-Ablauf */
#define LB_B_FIRE 6

#define LB_MAXB 9
#define LB_CACHE 64
#define LB_COST 1024
#define LB_VJUMP 80.0 /* W732: hoechstes plausibles Bodentempo (m/s) der Spur; darueber = Sprung (Neustart), Tempo bleibt */
#define LB_VWIN 4     /* W732: Eigentempo des Fahrers aus der Ortsaenderung ueber 4 Ticks (0,2 s) - die Lage springt je Tick (Spur TR1: 11-68 % der
                       * Werte > 30 % neben dem 0,25-s-Mittel, Ausreisser bis 60 m/s); verrauschtes Eigentempo loeste Bremsen und Zurueckschalten aus.
                       * Das Weltbild (vel) bleibt je Tick: geglaettet stand die Ausparklogik am Stapelstart (Mission 0 Seite 1: 34 -> 62 s bis 200 m) */
#define LB_VH 8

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

#define LB_WD_N 8 /* W810: Entfernungsbaender Waffe x Entfernung (<150/<300/<450/<600/<800/<1000/<1300/sonst m) */
static int lb_wd_band(double d)
{
    return d < 150.0 ? 0 : d < 300.0 ? 1 : d < 450.0 ? 2 : d < 600.0 ? 3 : d < 800.0 ? 4 : d < 1000.0 ? 5 : d < 1300.0 ? 6 : 7;
}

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
    int lc_on, lc_shot; u32 lc_t0, lc_n, lc_sum, lc_lost; /* dasselbe ab Lock im Kontakt (Ziel sichtbar in Waffenreichweite) */
    /* W810: Waffe x Entfernung (Band lb_wd_band) - Ticks mit Ziel in Sicht je mitgefuehrter Klasse mit Munition (Abstand zum Ziel), Schuesse
     * (Abstand beim Abzug), Treffer und Schaden (Abstand beim Treffer; Folgeschaden derselben Salve beim Band des Treffers) */
    u32 wd_t[BOT_WC_COUNT][LB_WD_N], wd_s[BOT_WC_COUNT][LB_WD_N], wd_h[BOT_WC_COUNT][LB_WD_N], wd_d[BOT_WC_COUNT][LB_WD_N]; int wd_lb;
    /* W810: Annaeherung (Absicht Angriff/Flanke, Ziel sichtbar, gewaehlte Gefechtsdistanz >= 100 m naeher als jetzt) je Band: Ticks, Summe eigenes Tempo
     * zum Ziel hin x 10, Summe Tempo des Ziels von mir weg x 10 (beide aus der Spur), Ticks mit eigenem Tempo zum Ziel < 3 m/s */
    u32 wa_n[LB_WD_N], wa_slow[LB_WD_N]; double wa_v[LB_WD_N], wa_tv[LB_WD_N];
    u32 wg_t[LB_WD_N][LB_WD_N]; /* W810: Ticks Absicht Angriff/Flanke mit Ziel in Sicht je Abstand zum Ziel (Zeile) x gewaehlter Gefechtsdistanz eng_dist (Spalte) */
    u32 ord_hits;         /* W731: Treffer auf das ATTACK-Ziel des Fuehrers */ /* W702: Ticks, BLNC-/Bit-6-Flanken je Klasse Tempo x Drehhebel (LB_BAL_N) */
    /* W890 CTC (nur Zaehler): Aufnahmen gegnerischer/eigener Container, Ticks getragen, Wertungen, Abschuesse gegnerischer Traeger, Ticks <= 150 m am
     * eigenen bzw. gegnerischen Container, Ticks <= 300 m am gegnerischen Traeger, Ticks je CTC-Rolle (BOT_CTC_*) */
    u32 ctc_pick_e, ctc_pick_o, ctc_carry, ctc_cap, ctc_ckill, ctc_near_own, ctc_near_enemy, ctc_near_ecar, ctc_role[8];
    u32 cq_role[4], cq_in;  /* W893 Conquest (nur Zaehler): Ticks je Rolle (BOT_CQ_*), Ticks mit eigenem Einnahme-Fortschritt (im Radius einer Basis) */
    /* W918 Gefecht (nur Zaehler, Zeile LOCBOT-FIGHT; Gefecht = Kontakt ct: Ziel sichtbar in Reichweite einer Waffe): Ticks / davon Stand (< 1 m/s) /
     * Summe Quertempo zur Linie zum Ziel x 10 / Ticks Quertempo >= 3 m/s / Schaden genommen im Gefecht / Ticks LP < 35 % / davon Rueckzug (Absicht
     * Rueckzug oder Tempo vom Ziel weg >= 2 m/s) / Abzug-Ticks auf das Ziel / davon ein Verbuendeter im Kontakt mit demselben Ziel (Fokus) */
    u32 fg_n, fg_stand, fg_lat10, fg_lathi, fg_dmgin, fg_low, fg_lowret, fg_fire, fg_focus, fg_dmg_prev;
    u32 fg_int[BOT_INT_COUNT], fg_int_dmg[BOT_INT_COUNT]; /* W918: Gefechts-Ticks / Schaden genommen je Absicht */
    u32 es_n, fg_es[4]; /* W918 Block 6: Ticks mit Abschirmpunkt; Gefechts-Ticks / Schaden genommen mit Abschirmpunkt, dito in der Rolle Begleiter */
} lb_kpi_t;

typedef struct {
    int slot, side, vt, prof, arche, inited;
    int fac;              /* W863: Fraktion fuer den Pilotblock (lbr_game_faction), -1 = wie der Host */
    int power;            /* W738: Staerkeregler 0..BOT_POWER_MAX (Liste: Stufe x 100 + fein), -1 = Profil prof ausserhalb der Skala (Referenz) */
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
    int sp_from, sp_to; u32 sp_k0, sp_logn; double sp_v[5]; /* DIAG W732 Gangprobe: Tempo beim Gangwechsel und 1/3/6/10 s danach */
    double dp_x, dp_z, dp_yaw, dp_e0, dp_emin; u32 dp_move; /* DIAG W690 Dodgeprobe: Lage/Energie zu Versuchsbeginn */
    double ap_x, ap_z, ap_y, ap_v[40]; int ap_ok, ap_on, ap_g; u32 ap_k0, ap_logn; /* DIAG W734 Anfahrprobe: Lage zu Versuchsbeginn, Tempo alle 0,5 s */
    u32 human_ticks;      /* DIAG W717: Testfolge Mensch - Ticks im Stand vor dem Gegner */
    u32 ml_k0; int ml_tgt, ml_hp0, ml_hit0, ml_fs; /* DIAG W805 Nahkampf: Abzug-Tick, Ziel, Ziel-LP und Nahkampftreffer (VT+0x910) beim Abzug, Nebenabzug
                                                    * im vorigen Tick */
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
    int chaff_n; u32 chaff_throw; /* W733: Chaff-Vorrat VT+0x2F8 (nur fuer den Wurf: sinkt = Leuchtkoerper sichtbar) und Tick des letzten Wurfs */
    u32 hk[LB_VH]; double hx[LB_VH], hz[LB_VH]; int hn, hi; /* W732: letzte Lagen (Tick, x, z) fuer das Tempo ueber LB_VWIN Ticks */
    double va;    /* W732: Bodentempo (m/s) ueber LB_VWIN Ticks */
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
    int host_side;        /* W824 K32: Spielseite des Hosts (Platz 0), Seiten der Liste gelten relativ dazu */
    u32 seed;
    lb_bot_t b[LB_MAXB];
    lb_bot_t pb;          /* DIAG loc_bots_player: eigener Platz */
    lb_trk_t trk[10];
    u32 trk_tick; int trk_have;
    lb_pj_t pj[LB_PROJ_MAX]; int npj; /* W668 */
    u32 player_hits, player_deaths, player_dmg;
    u32 n_main, n_sub, n_chaff;
    bot_squad squad;      /* W731: Befehlszustand (Flanken, Ereignisse) - Block ohne Zeiger wie bot_state */
    int64_t comm_shown;   /* W731: Ereignisse bis zu diesem Tick angezeigt (keine doppelte Anzeige bei Wiederholung) */
    unsigned nf_n[4], nf_enemy, nf_replay; /* W802: gezeigte Meldungen je Art (LBN_*), nicht gezeigt Gegner/Wiedergabe (nur Anzeige, kein Bot-Zustand) */
    int comm_raste;       /* W731 TEST: Tuner-Raste der Testfolge Mensch */
    struct {              /* W890 CTC je Container (Index = Seite des Containers; nur Zaehler fuer die Messung) */
        int have, carrier, away; double hx, hy, hz, x, y, z; int stock;
        u32 pick[2], carry[2], cap, drop, ret, kill, away_t;  /* pick/carry: [0] eigene Seite, [1] Gegenseite */
    } ctc[2];
    int cq_have, cq_own[BOT_MAX_BASES]; u32 cq_take[2], cq_lost; /* W890 Conquest (nur Zaehler): Besitzer je Basis, Einnahmen je Seite, neutral geworden */
    int cq_hold[BOT_MAX_BASES]; u32 cq_wtake[2], cq_wsum[2]; /* W893: Kassen-Seite je Basis, Einnahmen mit Wertuebertrag je Seite und Summe der Werte */
    /* W893: hoechster Fortschritt je Basis und Seite im letzten Tick; abgebrochene Einnahmen (Fortschritt >= 100 faellt auf 0) je Seite nach Ursache
     * 0 umkaempft (Gegner im Radius, 2D), 1 Einnehmer zerstoert, 2 Radius verlassen; Ticks mit Fortschritt > 0 je Seite */
    int cq_pm[BOT_MAX_BASES][2], cq_pb[BOT_MAX_BASES][2]; u32 cq_abort[2][3], cq_prog_t[2];
    struct {              /* W918 Block 9 DIAG Gefechtslabor (loc_bots_duel): Phase 0 Anfahrt, 1 Gefecht, 2 Ende (Zeile LOCBOT-DUEL) */
        int ph, relby, first_side, side[10], in[10], dead[10], hp0[10], hpc[10];
        u32 t0, rel, first, fire[2], alive_t[2]; double rdist;
    } duel;
    int test_left_set; /* W958 TEST loc_test_mission_s: Restzeit dieser Mission schon gekuerzt */
} s_lb;
static loc_bot_radio_fn s_radio; /* W731: Funk-Schnittstelle (F2) */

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

/* W836 KAMP-K30: System Link oder Xbox-Live-Sitzung (Kampagne, Live Free Mission) - dieselbe Pruefung wie die Liste
 * (loc_rule_botnet: Spielmodus [0x72799C] + Live-Fluss) */
int loc_bot_session(void)
{
    return s_inst && loc_rule_botnet();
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
    vm->lock_range = 2500.0; /* W730: Kandidat wie FUN_000B4C90 bis 250000 cm (vorher Schaetzung 1500 m; Steilfeuer reicht bis 2000 m) */
    vm->lock_cone = 0.35;
    vm->lock_lead = 0.0;
    vm->weapon_height = 14.0;
    vm->target_height = 9.0;
    vm->view_range = 2500.0;
    vm->hatch_ticks = 3;
    vm->water_gear_max = 3; /* W663 Gangprobe G2: im Wasser 4./5. Gang 0 m/s */
    vm->steep_slope = 0.35;
    vm->steep_gear_max = 2;
    vm->g5_up = BOT_LOC_G5_UP;     /* W732 Gangprobe (Mission 0, 9 VTs, 4 Typen, Tempo ueber 4 Ticks): der 5. Gang zieht ab 0,45 x v_max; die alte Schwelle 0,55 */
    vm->gear_stage = 1;            /* W734: Schaltfolge nach Tempo (Anfahrprobe, bot_api.h) */
    vm->g5_down = BOT_LOC_G5_DOWN; /* 0,55/0,45 war richtig gedacht, lag aber fuer schnelle VTs ueber der 30-m/s-Kappe der Spur (s. LB_VJUMP) bzw. knapp unter der Spitze des 4. Gangs (0,60) und wurde im Gelaende kaum erreicht (Marsch 61-64 % im 4. Gang, W732) */
    vm->deep_depth = 6.0;   /* W663 Lauf I8M2: leichte VTs (Typ 5/14) standen in ~9 m Wasser im 3. Gang */
    vm->deep_gear_max = 2;
    vm->lock_fire = 1; /* W663 Lauf I7M2: ohne Lock 1/186 Treffer, mit Lock 47/143 */
    /* W730: das Spiel legt das Rohr selbst (Zielpunkt VT+0x300/+0x30C: Lock -> Zielknoten, sonst Auge + Strahl x Reichweite; Elevation
     * FUN_000CCB30). Steilfeuer ohne Lock flog fest auf r_max (Lauf S21: 72/72 Granaten ohne Lock, Abschuss-Nick 0,76-0,82 rad bei
     * Arm 0,20-0,61, Granate endet 1,79-1,93 km vom Schuetzen bei Zielen auf 0,84-1,97 km) */
    vm->aim_rmax = 1;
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
/* W803 BOT-FIXED-MOUNTS (#245): Ausruestungsregel des Spiels fuer VT-Typ vt (0..31) aus seinen Tabellen - dieselben, die die
 * Ausruestung eines Menschen benutzt (FUN_00067B70): Slot-Sperre 0x281140[vt] + Werks-Ausruestung 0x2810B0[vt] = feste Waffe,
 * Auswahlliste 0x285C20/24[vt*6] ohne den Filter FUN_000CFC10 (Waffe +0xB Bit 0x10) = waehlbar, Gewicht Waffe +0x38, STD eng +0xB4.
 * Nur lesen (statische Tabellen + geladene Waffentabellen), auch fuer die Anzeige im Overlay. 1 = Regel gefuellt. */
static int lb_wfilter(int blk, unsigned id) /* wie FUN_000CFC10, mit Zeigerpruefung: 1 = nicht waehlbar */
{
    u32 a = rd32((blk ? LB_WDEF_SUB : LB_WDEF_MAIN) + 4u * id), q;
    if (!a) return 0;
    q = rd32((blk ? LB_WDEF_SUB2 : LB_WDEF_MAIN2) + 4u * rd32(a + 4u));
    return q && (rd8(q + 0xBu) & 0x10u) != 0;
}

static int lb_rule(int vt, lbl_rule *r)
{
    u32 rec, pf, pw, tab[2];
    int blk, k, s;
    memset(r, 0, sizeof *r);
    memset(r->fixed, LBL_NONE, sizeof r->fixed);
    if (vt < 0 || vt >= LBL_NTYPES) return 0;
    rec = LB_ROLES + (u32)vt * 0x18u;
    for (blk = 0; blk < 2; blk++) {
        u32 cnt = rd32(LB_WCNT + 4u * (u32)blk), lst = rd32(rec + 4u * (u32)blk);
        tab[blk] = rd32(LB_WTAB + 4u * (u32)blk);
        if (!tab[blk] || cnt == 0 || cnt > 64u || !lst) return 0;
        r->n[blk] = (int)cnt;
        for (k = 0; k < (int)cnt; k++) r->weight[blk][k] = (uint8_t)rd8(tab[blk] + (u32)k * 0x54u + 0x38u);
        for (k = 0; k < 64; k++) { /* Liste bis 0xFE; 0xFF = "leer" (kein Filter) */
            unsigned id = rd8(lst + (u32)k);
            if (id == 0xFEu) break;
            if (id < cnt && !lb_wfilter(blk, id)) r->pick[blk][id] = 1;
        }
    }
    pf = rd32(LB_FIXED + 4u * (u32)vt);
    pw = rd32(LB_FACTORY + 4u * (u32)vt);
    for (s = 0; pf && s < 6; s++)
        if (rd8(pf + (u32)s)) {
            unsigned id = pw ? rd8(pw + (u32)s) : 0xFFu;
            if (id >= (unsigned)r->n[s / 3]) return 0; /* gesperrt ohne Werkswaffe: Tabellen nicht wie erwartet */
            r->fixed[s] = (uint8_t)id;
        }
    r->cap = (int)rd32(LB_ENG + (u32)vt * 0xC0u + 0xB4u);
    return r->cap > 0;
}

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
            wd->aim_min = rdf(w + 0x20u) * sc; /* W730: FUN_000CCB30 Fall 0/4 - Auto-Elevation erst ab dieser Entfernung */
            { /* W730: FUN_000CF220 - Flugbahntyp 0/4/10 mit v, sonst mit Waffe+0x08 x 0,8 x v (Raketen; 0 = v), ohne den Eigenfahrt-Anteil */
                double f8 = rdf(w + 0x08u);
                wd->v_aim = (traj == 0u || traj == 4u || traj == 10u || f8 == 0.0) ? wd->v_proj : f8 * 0.8 * wd->v_proj;
            }
            /* W733: Lenkklasse (Waffe+0x3D, FUN_000CBAA0), Zuender (Waffe+0x4C, FUN_000D3C50), Wirkradius (Waffe+0x18, FUN_000CF8F0),
             * Beschleunigung der Raketen (Waffe+0x08 Hoechstfaktor, Waffe+0x0C je Tick; FUN_000CB360/FUN_000CBAA0) */
            wd->guide = (int)rd8(w + 0x3Du);
            wd->fuse = (int)(int16_t)rd16(w + 0x4Cu);
            wd->burst_r = rdf(w + 0x18u) * sc;
            wd->v_max_f = rdf(w + 0x08u);
            wd->accel_f = rdf(w + 0x0Cu);
            /* W800: Flaechenwirkung (FUN_000D52A0): Mindestschaden Waffe+0x36 fuer jeden VT im Wirkradius ausser dem direkt getroffenen
             * (0 = voller Schaden auch in der Flaeche); Faecher der Mehrfachraketen je Rakete Waffe+0x3E Grad (FUN_000CCFB0) */
            wd->dmg_min = (int)(int16_t)rd16(w + 0x36u);
            wd->fan_deg = (double)rd8(w + 0x3Eu);
            wd->valid = BOT_WD_PROJ | BOT_WD_BURST | BOT_WD_SPREAD | BOT_WD_INDIRECT | BOT_WD_GUIDED | BOT_WD_SCOPE |
                        BOT_WD_STILL | BOT_WD_MELEE | BOT_WD_AREA | BOT_WD_GRAVITY | BOT_WD_ENERGY | BOT_WD_TRAJ | BOT_WD_AIMMIN | BOT_WD_VAIM |
                        BOT_WD_GUIDE;
            /* W805: Nahkampf-Trefferpruefung (Zuender 5, FUN_000D61F0): Nebenwaffen 0x0C-0x0F (205-PT, 22b-PT, Stun-R, Cut-B) schlagen vom Waffenknoten
             * in Waffenrichtung mit Strahllaenge Waffe+0x18, 0x10/0x1E/0x20 (Bang-N, Shld-B) vom Rumpfknoten mit doppelter Laenge */
            if (wd->melee) {
                wd->melee_body = i == 0x10 || i == 0x1E || i == 0x20;
                wd->melee_len = wd->burst_r * (wd->melee_body ? 2.0 : 1.0);
                wd->valid |= BOT_WD_MELEE_LEN;
            }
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
            if (vd->allowed) { /* W803: feste Waffen und waehlbare Waffen nach der Ausruestungsregel */
                lbl_rule r;
                int s2, w2;
                if (lb_rule(t, &r)) {
                    for (s2 = 0; s2 < BOT_WSLOTS; s2++)
                        vd->fixed[s2] = r.fixed[s2] == LBL_NONE ? BOT_NONE : (uint16_t)(s2 < 3 ? r.fixed[s2] : s_lb.n_main + r.fixed[s2]);
                    for (w2 = 0; w2 < r.n[0]; w2++)
                        if (r.pick[0][w2]) vd->pick |= (uint64_t)1 << w2;
                    for (w2 = 0; w2 < r.n[1] && (int)s_lb.n_main + w2 < 64; w2++)
                        if (r.pick[1][w2]) vd->pick |= (uint64_t)1 << (s_lb.n_main + (u32)w2);
                    vd->valid |= BOT_VD_FIXED;
                }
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

/* W738 DIAG (nur Labor): Staerkeregler je Spielseite statt der Stufe der Liste */
static void lb_power_diag(lb_bot_t *b)
{
    int pw = b->side == 0 ? g_cfg.loc_bots_power_side0 : b->side == 1 ? g_cfg.loc_bots_power_side1 : -1;
    if (pw < 0) return;
    b->power = pw > BOT_POWER_MAX ? BOT_POWER_MAX : pw;
    b->prof = b->power / BOT_POWER_STEP;
}

/* W738: wirksames Profil eines Bots (Staerkeregler bzw. eingebautes Profil ausserhalb der Skala); DIAG-A/B je Feld (nur Labor) */
static void lb_profile(const lb_bot_t *b, bot_profile *out)
{
    if (b->power >= 0) bot_profile_power(b->power, out);
    else *out = *bot_profile_builtin(b->prof);
    if (g_cfg.loc_bots_ab_fields && g_cfg.loc_bots_ab_prof >= 0 && g_cfg.loc_bots_ab_prof < BOT_PROFILE_COUNT &&
        b->side == g_cfg.loc_bots_ab_side) {
        int i, n = bot_profile_fields(NULL);
        for (i = 0; i < n && i < 32; i++)
            if (g_cfg.loc_bots_ab_fields & (1u << i)) bot_profile_copy_field(out, bot_profile_builtin(g_cfg.loc_bots_ab_prof), i);
    }
    if (g_cfg.loc_bots_ab_wpos >= 0 && b->side == g_cfg.loc_bots_ab_side) /* W807 DIAG: Stellungsguete fuer die A/B-Seite */
        out->w_pos = (g_cfg.loc_bots_ab_wpos > 100 ? 100 : g_cfg.loc_bots_ab_wpos) / 100.0;
    if (g_cfg.loc_bots_ab_evtime >= 0 && b->side == g_cfg.loc_bots_ab_side && b->prof == BOT_PROFILE_GODLIKE) /* W918 Block 12 DIAG: Godlike-Ausweich-Timing */
        out->evade_timing = (g_cfg.loc_bots_ab_evtime > 100 ? 100 : g_cfg.loc_bots_ab_evtime) / 100.0;
    if (g_cfg.loc_bots_ab_w918 && (b->side == 0 || b->side == 1)) { /* W918 DIAG: Gefechtsbausteine je Seite aus (= main) */
        unsigned m = b->side == g_cfg.loc_bots_ab_side ? (g_cfg.loc_bots_ab_w918 & 0xFFu) : ((g_cfg.loc_bots_ab_w918 >> 8) & 0xFFu);
        /* Bits 0-4 frei (w_strafe, w_lowret, w_escfight, w_strafe_base, w_strafe_cov in W938 entfernt) - nicht neu vergeben */
        if (m & 32u) out->w_escort = 0.0;
        if (m & 64u) out->w_armface = 0.0; /* W918 Block 11: Rumpf zum Ziel aus (Standard seit Block 11 nach Stufe an) */
    }
    if (g_cfg.loc_bots_ab_escmode && (b->side == 0 || b->side == 1)) { /* W918 Block 6 DIAG: Begleitungs-Varianten je Seite an */
        unsigned m = b->side == g_cfg.loc_bots_ab_side ? (g_cfg.loc_bots_ab_escmode & 0xFFu) : ((g_cfg.loc_bots_ab_escmode >> 8) & 0xFFu);
        /* Bits 0-2 und 4 frei (w_esc_eng, w_esc_near, w_path_thr, w_af_notake in W938 entfernt) - nicht neu vergeben */
        if (m & 8u) out->w_armface = 1.0; /* W918 Block 7 */
        if (m & 32u) out->w_armface = out->model >= 2 ? 1.0 : (out->model == 1 ? 0.5 : 0.0); /* W918 Block 10: nach Stufe (Rekrut aus, Veteran halb, Ass/Godlike voll) */
    }
    if (b->side == g_cfg.loc_bots_ab_side) { /* W918 Block 3 DIAG: Begleiter-Abschirmung fuer die A/B-Seite in Prozent (-1 = Profil; Querversatz-Schalter in W938 entfernt) */
        if (g_cfg.loc_bots_ab_escort >= 0) out->w_escort = (g_cfg.loc_bots_ab_escort > 100 ? 100 : g_cfg.loc_bots_ab_escort) / 100.0; /* W918 Block 3 */
    }
    /* ---- W921 DIAG: Waffen-Bausteine je Seite gegenueber dem Standard umschalten, Bits 0-7 Seite loc_bots_ab_side, Bits 8-15 die andere ---- */
    if (g_cfg.loc_bots_ab_side == 0 || g_cfg.loc_bots_ab_side == 1) {
        unsigned own = g_cfg.loc_bots_ab_w921 & 0xFFu, oth = (g_cfg.loc_bots_ab_w921 >> 8) & 0xFFu;
        bot_w921_lab(g_cfg.loc_bots_ab_side == 0 ? own : oth, g_cfg.loc_bots_ab_side == 0 ? oth : own);
    }
    if (g_cfg.loc_bots_duel > 0 && !g_cfg.loc_bots_duel_cq) out->feat &= ~BOT_F_CQ; /* W918 Block 9 DIAG Gefechtslabor: reines Gefecht ohne Conquest-Rollen */
}

/* Ausruestung waehlen (deterministisch: Seed, Platz, Spieltabellen) */
static void lb_choose(lb_bot_t *b, int idx, int conquest, int player_vt)
{
    static const int k_rot[] = {BOT_AT_LIGHT, BOT_AT_MEDIUM, BOT_AT_SNIPER, BOT_AT_BASIC, BOT_AT_SUPPORT, BOT_AT_ASSAULT,
                                BOT_AT_SCOUT, BOT_AT_MEDIUM, BOT_AT_LIGHT};
    bot_profile prv;
    const bot_profile *pr = &prv;
    uint64_t allow = 0;
    int t, vt = -1;
    const char *list = g_cfg.loc_bots_vt;
    int gensel = b->vtsel >= LBR_VT_GEN1 && b->vtsel <= LBR_VT_GEN3, preset;
    (void)player_vt;
    lb_profile(b, &prv); /* W738 */
    for (t = 0; t < s_map.n_vts && t < 35; t++) {
        u32 price = rd32(LB_ENG + (u32)t * 0xC0u + 0xA0u);
        if (s_map.vt[t].hp <= 0.0) continue;
        /* Zufall im Conquest: guenstige VTs (die Seite verliert je Zerstoerung den Preis, LOC_BOT §13). Bei gewaehlter
         * Generation gilt die Generation: das erste Ausruecken geht immer (Gen-Wert 70/100/120 > Preis 20/65/100). */
        if (conquest && !gensel && price > 45u) continue;
        if (s_map.vt[t].hp > 6500.0) continue; /* Festungen (12000/15000 LP) nur als Einzel-VT */
        allow |= (uint64_t)1 << t;
    }
    /* W958 (Nutzer): Kampagne - nur VTs der Fraktion der eigenen Seite (Liste des Hosts, alle Clients gleich; im Live-Free-
     * Labor mit fac_lab ebenso). Laborliste loc_bots_vt gilt in der Kampagne nicht (Nachtrag 3). */
    if (b->fac >= 0) allow = lce_vt_mask_faction(allow, s_map.n_vts < 35 ? s_map.n_vts : 35, b->fac + 1);
    if (b->fac >= 0 || loc_rule_fac_session() == LBR_FS_CAMPAIGN) list = NULL;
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
    if (vt < 0 && b->vtsel == LBR_VT_SINGLE && b->vtype >= 0 && b->vtype < s_map.n_vts && s_map.vt[b->vtype].hp > 0.0 &&
        (b->fac < 0 || lbr_vt_faction(b->vtype) == b->fac + 1))
        vt = b->vtype; /* W705: Einzel-VT der Liste (vom Host gewaehlt, gilt in jedem Modus; W958 Kampagne: der Seitenfraktion) */
    if (vt < 0 && (allow || b->fac < 0)) { /* ohne Kampagne unveraendert */
        int at = k_rot[(idx + (int)(b->seed % 3u)) % (int)(sizeof k_rot / sizeof k_rot[0])];
        vt = bot_pick_vt_mask(at, &s_map, pr, b->seed, b->slot, allow);
    }
    if (vt < 0 && b->fac >= 0) vt = lce_gen1_vt(b->fac + 1); /* W958: Gen 1 der Seite */
    if (vt < 0) vt = 5;
    b->vt = vt;
    b->arche = s_map.vcaps[vt].archetype;
    /* W705/W803: Waffen nach der Ausruestungsregel des Spiels (lb_rule: feste Waffen in ihrem Slot, freie nur waehlbare, Summe <= STD) -
     * Einzel-VT mit dem gewaehlten Preset, sonst ein passendes nach Seed; passt das Preset nicht ohne Verlust, eigene Wahl
     * (bot_pick_loadout, ebenfalls nach der Regel), zuletzt die leichteste waehlbare Haupt-/Nebenwaffe (nie ohne Waffe) */
    /* W738 DIAG loc_bots_mirror (nur Labor): Preset je VT-Typ statt je Platz - gleiche VTs tragen auf beiden Seiten dieselben Waffen (sonst
     * zog jeder Platz sein Preset aus dem eigenen Seed: Turnier W738 M0, VT 18 Seite 0 Preset 1 mit 7551 Schaden, Seite 1 Preset 0 ohne) */
    preset = (b->vtsel == LBR_VT_SINGLE && vt == b->vtype) ? b->preset
             : lbl_pick_auto(vt, g_cfg.loc_bots_mirror ? lb_mix(s_lb.seed, 0x3110u + (u32)vt) : b->seed);
    b->preset = -1;
    {
        lbl_rule r;
        uint8_t w[6], want[6];
        int s, lost = 0, how = 0;
        if (!lb_rule(vt, &r)) {
            HLOG_W("LOCBOT: VT %d ohne Ausruestungsregel - eigene Wahl ohne Regel", vt);
            bot_pick_loadout(&s_map, vt, pr, b->seed, b->slot, 2, 2, b->wpn);
            return;
        }
        if (lbl_preset_apply(vt, preset, &r, w, &lost) && lost == 0) {
            b->preset = preset;
        } else {
            uint16_t pick[6];
            bot_pick_loadout(&s_map, vt, pr, b->seed, b->slot, 2, 2, pick);
            for (s = 0; s < 6; s++) want[s] = (uint8_t)(lb_game_wid(s < 3 ? 0 : 1, pick[s]) & 0xFFu);
            how = 1;
            if (!lbl_rule_apply(&r, want, want + 3, w, NULL)) {
                how = 2;
                if (!lbl_rule_basic(&r, w)) how = 3;
            }
        }
        if (how) HLOG_I("LOCBOT: Platz %d VT %d Preset %d %s - %s", b->slot, vt, preset, lost ? "verliert Waffen" : "passt nicht",
                        how == 1 ? "eigene Wahl" : how == 2 ? "leichteste Waffen" : "keine gueltige Ausruestung");
        lbl_ids_to_slots(w, (int)s_lb.n_main, (int)s_lb.n_sub, b->wpn, BOT_NONE);
    }
}

/* DIAG W803 (loc_bots_diag, S68 im Spiel): fuer jeden VT-Typ der Spieldaten die Ausruestungsregel, jedes Preset und die eigene
 * Wahl fuer 64 Seeds x 10 Plaetze (wie lb_choose) - feste Waffen im Originalslot, alles gueltig (lbl_rule_check); Log je VT mit
 * festen Slots und eine Summe. Nur lesen, aendert keinen Zustand (bot_pick_loadout ist rein). */
static void lb_rule_selftest(void)
{
    int vt, p, nvt = 0, nfix = 0, pre_ok = 0, pre_n = 0, pre_lost = 0, own_ok = 0, own_n = 0, fix_ok = 0, fix_n = 0, det = 1;
    for (vt = 0; vt < LBL_NTYPES; vt++) {
        lbl_rule r;
        uint8_t w[6], w2[6];
        char why[96], fx[96];
        int s, o = 0, lost;
        uint32_t sd;
        if (s_map.vt[vt].hp <= 0.0) continue;
        if (!lb_rule(vt, &r)) {
            HLOG_E("LOCBOT-S68: VT %d ohne Regel", vt);
            continue;
        }
        nvt++;
        fx[0] = 0;
        for (s = 0; s < 6; s++)
            if (r.fixed[s] != LBL_NONE) {
                nfix++;
                o += _snprintf_s(fx + o, sizeof fx - (size_t)o, _TRUNCATE, " %s%d=%s(%u)", s < 3 ? "H" : "N", s % 3 + 1,
                                 lbl_weapon_name(s / 3, r.fixed[s]), r.fixed[s]);
                if (o < 0) o = (int)strlen(fx);
            }
        if (fx[0]) HLOG_I("LOCBOT-S68: VT %d %s fest:%s STD %d", vt, lbl_vt_name(vt), fx, r.cap);
        for (p = 0; p < lbl_npresets(vt); p++) {
            int ok = lbl_preset_apply(vt, p, &r, w, &lost);
            pre_n++;
            pre_ok += ok;
            pre_lost += lost > 0;
            if (!ok || lost) {
                lbl_rule_check(&r, w, why, (int)sizeof why);
                HLOG_E("LOCBOT-S68: VT %d Preset %d %s (verliert %d)", vt, p, ok ? "gueltig" : why, lost);
            }
            for (s = 0; s < 6; s++)
                if (r.fixed[s] != LBL_NONE) { fix_n++; fix_ok += w[s] == r.fixed[s]; }
        }
        for (sd = 1; sd <= 64; sd++)
            for (p = 0; p < 10; p++) {
                uint16_t pk[6], pk2[6];
                uint8_t want[6];
                int ok;
                bot_pick_loadout(&s_map, vt, bot_profile_builtin(0), sd * 2654435761u, p, 2, 2, pk);
                bot_pick_loadout(&s_map, vt, bot_profile_builtin(0), sd * 2654435761u, p, 2, 2, pk2);
                if (memcmp(pk, pk2, sizeof pk)) det = 0;
                for (s = 0; s < 6; s++) want[s] = (uint8_t)(lb_game_wid(s < 3 ? 0 : 1, pk[s]) & 0xFFu);
                ok = lbl_rule_apply(&r, want, want + 3, w, NULL);
                lbl_rule_apply(&r, want, want + 3, w2, NULL);
                if (memcmp(w, w2, sizeof w)) det = 0;
                if (!ok) ok = lbl_rule_basic(&r, w);
                own_n++;
                own_ok += ok;
                for (s = 0; s < 6; s++)
                    if (r.fixed[s] != LBL_NONE) { fix_n++; fix_ok += w[s] == r.fixed[s]; }
            }
    }
    HLOG_I("LOCBOT-S68: %d VTs, %d feste Slots; Presets %d/%d gueltig, %d mit Verlust; eigene Wahl %d/%d gueltig; feste Waffe im Slot "
           "%d/%d; deterministisch %d - %s", nvt, nfix, pre_ok, pre_n, pre_lost, own_ok, own_n, fix_ok, fix_n, det,
           (pre_ok == pre_n && !pre_lost && own_ok == own_n && fix_ok == fix_n && det && nvt == LBL_NPLAY) ? "ok" : "FEHLER");
}

#define LB_PILOT_FAC_SHOWN 0x07u /* W863: angezeigte Fraktion (FUN_000F4E70: Seite 0/1 -> Sitzungsattribut) */
#define LB_PILOT_FAC_OWN 0x3Bu   /* W863: eigene Fraktion (FUN_000DFE90; FUN_0011FC60 intern 0..2 -> Protokoll 1..3) */
void loc_bot_pilot_faction(uint8_t *pilot, int fac)
{
    if (!pilot || fac < 0 || fac > 2) return;
    pilot[LB_PILOT_FAC_SHOWN] = (uint8_t)fac;
    pilot[LB_PILOT_FAC_OWN] = (uint8_t)fac;
}

/* 1 = Bots vorbereitet. Baut Pilot und VT-Block je Bot-Platz aus dem Eintrag des Hosts (Platz 0). W863: in einer
 * Kampagnen-Sitzung mit Fraktion je Seite in der Liste bekommt jeder Bot die Fraktion seiner Seite (alle Clients aus
 * derselben Liste des Hosts, Teil der Pruefsumme). */
static int lb_prepare(void)
{
    int me = (int)rd32(LB_ME), mode = (int)rd32(LB_GMODE), i, n = 0, conquest, pside, hvt, e, src = 0, role = 0, camp, nfac = 0;
    int occ[10], aslot[LBR_MAX], aside[LBR_MAX];
    lbr_roster ros;
    u32 P = rd32(LB_PEERS), N = rd32(LB_NET), op = rd32(LB_OWNPILOT);
    const char *why = NULL;
    memset(&s_lb, 0, sizeof s_lb);
    if (!loc_rule_botnet()) why = "keine Bot-Sitzung (weder System Link noch Xbox-Live-Sitzung)";
    else if (!loc_ls_hooked()) why = "Entnahme-Haken fehlt (Lockstep-Haken nicht installiert)";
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
    if (g_cfg.loc_bots_diag) lb_rule_selftest();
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
    s_lb.host_side = lbr_host_side(occ, pside);
    lbr_assign(&ros, occ, s_lb.host_side, mode == 1, aslot, aside);
    camp = loc_rule_fac_session(); /* W863: LBR_FS_*, fuer alle Clients gleich */
    for (e = 0; e < ros.n && n < LB_MAXB; e++) {
        const lbr_bot *rb = &ros.b[e];
        lb_bot_t *b;
        if (aslot[e] < 0) continue; /* ohne Platz (voll bzw. Seite voll) */
        b = &s_lb.b[n];
        b->slot = aslot[e];
        b->seed = lb_mix(s_lb.seed, (u32)b->slot);
        b->prof = rb->skill;
        b->power = lbr_power(rb); /* W738 */
        b->vtsel = rb->vt;
        b->vtype = rb->vt == LBR_VT_SINGLE ? rb->vtype : -1; /* W705 */
        b->preset = rb->vt == LBR_VT_SINGLE ? rb->preset : 0;
        b->side = aside[e];
        b->fac = lbr_game_faction(&ros, rb->side, camp); /* W863: Seite der Liste (relativ zum Host) */
        if (b->fac >= 0) nfac++;
        if (g_cfg.loc_bots_skill_side1 >= 0 && b->side == 1) { /* DIAG W663 (Labor): andere Stufe fuer Seite 1 */
            b->prof = g_cfg.loc_bots_skill_side1 > BOT_PROFILE_REF ? BOT_PROFILE_REF : g_cfg.loc_bots_skill_side1; /* W691: 3 = Godlike, 4 = Referenz */
            b->power = b->prof <= BOT_PROFILE_GODLIKE ? bot_power_of_level(b->prof) : -1;
        }
        lb_power_diag(b);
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
        int w921_pmir = 0; /* W921 DIAG Block 2: Spiegelplatz des Eigenplatzes schon ausgeruestet */
        if (g_cfg.loc_bots_diag) lb_diag_pilot(ps);
        for (i = 0; i < n; i++) {
            lb_bot_t *b = &s_lb.b[i];
            uint8_t *pd = (uint8_t *)(uintptr_t)(P + 0x4Cu + (u32)b->slot * 0x300u);
            uint8_t *vd = (uint8_t *)(uintptr_t)(N + 0x1F70u + (u32)b->slot * 0x19Cu);
            int s;
            memcpy(pd, ps, 0x2A4u);
            memcpy(vd, vs, 0x19Cu);
            pd[0x24] = (uint8_t)b->side;
            loc_bot_pilot_faction(pd, b->fac); /* W863 */
            if (g_cfg.loc_bots_name) lb_set_name(pd, b->name);
            *(uint16_t *)(vd + 0) = (uint16_t)b->slot;
            *(uint16_t *)(vd + 2) = (uint16_t)b->vt;
            for (s = 0; s < 6; s++) *(uint16_t *)(vd + 8 + 2 * s) = lb_game_wid(s < 3 ? 0 : 1, b->wpn[s]);
            /* ---- W921 DIAG (Block 2, nur Labor: loc_bots_mirror=2 mit loc_bots_player): der Spiegelplatz des KI-Eigenplatzes (erster Bot der
             * Gegenseite mit der Host-VT) traegt die Waffen des Eigenplatzes. Sonst traegt der Eigenplatz die Spiel-Standardwaffen und sein
             * Spiegel das Bot-Preset (Labor W921: VT 0 Seite 0 Kanone, 84 Schuesse; Seite 1 Preset 1 Granatwerfer, 1 Schuss) - --seat war auf
             * Platz 0 keine Spiegelung (LOC_BOT_AI §53.7). ---- */
            if (g_cfg.loc_bots_mirror == 2 && g_cfg.loc_bots_player > 0 && !w921_pmir && b->vt == hvt && b->side != pside) {
                w921_pmir = 1;
                for (s = 0; s < 6; s++) {
                    uint16_t id = *(const uint16_t *)(vs + 8 + 2 * s);
                    *(uint16_t *)(vd + 8 + 2 * s) = id;
                    b->wpn[s] = lb_map_wid(s, id);
                }
                b->preset = -1;
                HLOG_I("LOCBOT-W921: Spiegelplatz %d (Seite %d, VT %d) traegt die Waffen des Eigenplatzes %u/%u/%u %u/%u/%u", b->slot, b->side, b->vt,
                       rd16(N + 0x1F70u + 8u), rd16(N + 0x1F70u + 10u), rd16(N + 0x1F70u + 12u), rd16(N + 0x1F70u + 14u), rd16(N + 0x1F70u + 16u),
                       rd16(N + 0x1F70u + 18u));
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        HLOG_W("LOCBOT: aus (Spielertabelle nicht lesbar) - Original laeuft weiter");
        return 0;
    }
    s_lb.n = n;
    if (nfac) { /* W863: Fraktion je Seite (Log fuer den Vergleich Host <-> Mitspieler) */
        static const char *const k_fac[3] = {"HSD", "PRF", "RB"};
        char sig[320];
        int k = 0, bad = 0;
        sig[0] = 0;
        for (i = 0; i < n; i++) {
            const lb_bot_t *b = &s_lb.b[i];
            int vf = lbr_vt_faction(b->vt); /* W958: Fraktion des geflogenen VT (Shop-Katalog) */
            if (b->fac < 0) continue;
            if (vf != b->fac + 1) bad++;
            if (k < (int)sizeof sig - 24)
                k += _snprintf_s(sig + k, sizeof sig - (size_t)k, _TRUNCATE, " %d:%s/VT%d %s%s", b->slot, k_fac[b->fac], b->vt,
                                 vf >= 1 && vf <= 3 ? k_fac[vf - 1] : "-", vf != b->fac + 1 ? "(!)" : "");
        }
        HLOG_I("LOCBOT-FAC: Fraktion je Seite (Kampagne) - Seite des Hosts %s, Gegenseite %s; Bots Platz:Fraktion/VT "
               "VT-Fraktion%s; VTs %s",
               lbr_game_faction(&ros, LBR_SIDE_ALLY, camp) >= 0 ? k_fac[lbr_game_faction(&ros, LBR_SIDE_ALLY, camp)] : "-",
               lbr_game_faction(&ros, LBR_SIDE_ENEMY, camp) >= 0 ? k_fac[lbr_game_faction(&ros, LBR_SIDE_ENEMY, camp)] : "-",
               sig, bad ? "NICHT fraktionsrein" : "fraktionsrein");
    } else if (ros.fac[0] || ros.fac[1]) {
        HLOG_I("LOCBOT-FAC: Liste mit Fraktion je Seite, aber keine Kampagnen-Sitzung - Bots wie der Host");
    }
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
            b->power = b->prof <= BOT_PROFILE_GODLIKE ? bot_power_of_level(b->prof) : -1; /* W738 */
            if (g_cfg.loc_bots_player != 7) lb_power_diag(b);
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
        HLOG_I("LOCBOT: Bot %d Platz %d Seite %d VT %d (Wahl %d) Preset %d Archetyp %d Profil %d (Staerke %d) Waffen %d/%d/%d %d/%d/%d", k,
               b->slot, b->side, b->vt, b->vtsel, b->preset, b->arche, b->prof, b->power, (int)(int16_t)lb_game_wid(0, b->wpn[0]), (int)(int16_t)lb_game_wid(0, b->wpn[1]),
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

/* ---- Regelung: Bot-Plaetze "so weit wie ich" (verschiebt weder kleinsten noch groessten Fuellstand) ---- */
static void lb_log(int final);

/* W824 KAMP-K32: Ergebnis-Schnappschuss am Missionsende. s_end_st: 0 leer, 1 schreibt, 2 bereit, 3 wird gelesen. */
static loc_bot_end s_end;
static volatile LONG s_end_st;
static void lb_end_note(void)
{
    int k, n = 0;
    if (InterlockedCompareExchange(&s_end_st, 1, 0) != 0 && InterlockedCompareExchange(&s_end_st, 1, 2) != 2)
        return; /* wird gerade gelesen: diese Mission ohne Schnappschuss (zwei Missionsenden binnen Millisekunden gibt es nicht) */
    memset(&s_end, 0, sizeof s_end);
    s_end.code = (int)rd32(0x306FC8u);
    s_end.pts[0] = (int)rd32(0x306A30u); /* W849: Punkte Spielseite 0/1, Zeitende nach Punkten (FUN_000F3200) */
    s_end.pts[1] = (int)rd32(0x306A34u);
    s_end.host_side = s_lb.host_side;
    s_end.mode = s_lb.mode;
    for (k = 0; k < s_lb.n && n < LOC_BOT_END_MAX; k++) {
        const lb_bot_t *b = &s_lb.b[k];
        loc_bot_end_bot *o = &s_end.b[n++];
        o->rel = b->side == s_lb.host_side ? 0 : 1;
        o->vt = b->vt;
        o->kills = (int)b->kpi.kills;
        o->deaths = (int)b->kpi.deaths;
    }
    s_end.n = n;
    InterlockedExchange(&s_end_st, 2);
}

int loc_bot_end_take(loc_bot_end *out)
{
    if (!out || InterlockedCompareExchange(&s_end_st, 3, 2) != 2) return 0;
    *out = s_end;
    InterlockedExchange(&s_end_st, 0);
    return 1;
}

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
        lb_end_note(); /* W824 K32: nur Zahlen (Code, Seiten, VT, Abschuesse/Verluste je Bot) */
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
/* TEST W735 (nur Labor): Seite ohne Lock (loc_bots_nolock Bit je Seite) */
static int lb_nolock(const lb_bot_t *b)
{
    return g_cfg.loc_bots_nolock && b->side >= 0 && b->side < 2 && ((g_cfg.loc_bots_nolock >> b->side) & 1);
}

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
        bot_profile pr; /* W738: Staerkeregler */
        lb_profile(b, &pr);
        b->inited = bot_init(&b->st, &s_map, b->slot, s_lb.mode == 1 ? -1 : b->side, &pr, b->vt, b->seed) == 0;
        b->st.measure = g_cfg.loc_bots_diag != 0; /* W813: Labor-Messung Stellung (W807/W809) nur mit Diagnose */
        if (g_cfg.loc_bots_ab_off && b->side == g_cfg.loc_bots_ab_side) b->st.prof.feat &= ~g_cfg.loc_bots_ab_off; /* DIAG W663: A/B im Labor */
        if (g_cfg.loc_bots_ab_on && b->side == g_cfg.loc_bots_ab_side) b->st.prof.feat |= g_cfg.loc_bots_ab_on; /* DIAG W699 */
        if (lb_nolock(b)) b->st.prof.feat &= ~(BOT_F_LOCKFIRE | BOT_F_FSS); /* TEST W735 */
    }
    bot_squad_init(&s_lb.squad); /* W731 */
    s_lb.comm_shown = -1;
    memset(s_lb.nf_n, 0, sizeof s_lb.nf_n); /* W802 */
    s_lb.nf_enemy = s_lb.nf_replay = 0;
    if (s_lb.pl_on && s_lb.map_ok) {
        bot_profile pr; /* W738 */
        lb_profile(&s_lb.pb, &pr);
        s_lb.pb.inited = bot_init(&s_lb.pb.st, &s_map, s_lb.pb.slot, s_lb.mode == 1 ? -1 : s_lb.pb.side, &pr, s_lb.pb.vt, s_lb.pb.seed) == 0;
        s_lb.pb.st.measure = g_cfg.loc_bots_diag != 0; /* W813 */
        if (g_cfg.loc_bots_ab_off && s_lb.pb.side == g_cfg.loc_bots_ab_side) s_lb.pb.st.prof.feat &= ~g_cfg.loc_bots_ab_off;
        if (g_cfg.loc_bots_ab_on && s_lb.pb.side == g_cfg.loc_bots_ab_side) s_lb.pb.st.prof.feat |= g_cfg.loc_bots_ab_on;
        /* TEST W735 (nur loc_bots_player=7): Testfolge Mensch ohne Lock - wie mit dem Fernrohr (sperrt den Lock): kein Lock-Knopf, freies Feuer mit
         * eigenem Zielen statt Lockfeuer/FSS; das Ziel bekommt keine Warnung (LOC_BOT_AI §28) */
        if ((g_cfg.loc_bots_player == 7 && !g_cfg.loc_bots_human_lock) || lb_nolock(&s_lb.pb)) s_lb.pb.st.prof.feat &= ~(BOT_F_LOCKFIRE | BOT_F_FSS);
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
    if (g_cfg.loc_bots_diag) { /* W810: Waffenwerte der KI (nur Zahlen aus dem Waffensatz) fuer die Auswertung Waffe x Entfernung */
        int wi;
        for (wi = 0; wi < s_map.n_weapons && wi < BOT_MAX_WEAPONS; wi++) {
            const bot_weapon_caps *wc = &s_map.wcaps[wi];
            if (wc->usable)
                HLOG_I("LOCBOT: Waffe %d c%d r=%.0f/%.0f/%.0f v=%.0f streu=%.4f dps=%.1f schuss=%.0f", wi, wc->cls, wc->r_min, wc->r_eff, wc->r_max,
                       wc->v_proj, wc->spread, wc->dps, wc->dmg_per_round);
        }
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

/* DIAG W730 (loc_bots_projdiag=2, nur Labor, nur Zahlen): je Geschoss eines VT eine Zeile beim Flugende - Bahn gegen das Ziel des
 * Schuetzen (Bot-Ziel beim Abschuss). Abschusspunkt +0x5C, Abschuss-Nick aus den ersten zwei Lagen, Arm VT+0x278 (unten positiv),
 * Rohr des Spiels VT+0x28C (Haupt) / VT+0x290 (Neben, beide unten positiv; FUN_0008E2B0/FUN_000CCB30 auf den Zielpunkt) und der
 * Zielpunkt des Spiels VT+0x300 / VT+0x30C (FUN_000B8B00: mit Lock der Zielknoten, ohne Lock Augenknoten + Strahl * Reichweite der
 * Waffe). Am Ende: Einschlag (letzte Lage) laengs/quer zur Linie Abschuss -> Ziel, Hoehe ueber dem Boden, kleinster Abstand zum
 * Zielknoten im Flug. Auswertung docs/belege/W730/w730_shots.py. Kennung = Eintrag (nur lokal, keine Wirkung auf die KI). */
/* W733: Lenkung und Ende je Geschoss (FUN_000CBAA0/FUN_000CB360/FUN_000CDD90): Flags im Flug (ODER, Ende), erster Tick mit 0x10000000
 * (Taeuschung: Chaff des Lock-Ziels VT+0x2FC > 0, Geschoss naeher als +0x58 = 500 m), 0x100000 (Sucher verloren: Ziel ausserhalb des
 * Kegels, Typ 3 60 Grad Gier), 0x400000 (Flugweg > Waffe+0x1C, danach faellt die Rakete), Abstand zum Ziel dabei (+0x50), Chaff-Zeit des
 * Ziels beim Abschuss und bei der Taeuschung; kleinste Hoehe ueber dem Boden im Flug; Gelaende ueber der Linie Abschusspunkt -> Zielknoten
 * und Augenknoten -> Zielknoten beim Abschuss (Hoehenraster, m, > 0 = verdeckt); Ende gegen den Spiel-Zielpunkt VT+0x300/+0x30C. */
typedef struct lb_shot_t {
    u32 p, t0, n, fl, flor, flend, t_dec, t_lost, t_rng;
    int owner, art, wid, traj, lock, tgt, tvt, chaff0, chaff_dec, fss; /* W800: fss = FSS des Schuetzen beim Abschuss (VT+0x94 Bit 16) */
    double mx, my, mz, x0, y0, z0, x, y, z, lp, arm, brl, ax, ay, az, tx, ty, tz, aim_h, dmin, bot_lk, d_dec, d_lost, hmin, los_mz, los_eye;
    double tv, tvq; /* W800: Zieltempo beim Abschuss (m/s) und quer zur Schusslinie */
    double hull_p, spd; /* W801: Rumpf-Nick VT+0x5B8 (roh) und Tacho VT+0x4DC (m/s) beim Abschuss */
    int ta0, thp0; /* W808: Ziel lebt / LP beim Abschuss (Spur) */
    double ly, ayaw, ovx, ovz, tvx, tvz, v1, dy_min, dh_min; /* W808: Abschuss-Gier (erste Lage -> zweite), Arm-Gier, Tempo Schuetze/Ziel (Spur), Geschosstempo erste Lage (m/s) */
} lb_shot_t;
static lb_shot_t s_shot[96];
static int s_nshot;
static u32 s_shot_log;
int bot_ballistic_pitch(double v, double g, double d, double h, int high, double *pitch); /* bot_caps.c */
static double lb_maxd(double a, double b) { return a > b ? a : b; }

static void lb_shot_end(const lb_shot_t *q, u32 tick)
{
    double ex = q->tx, ey = q->ty, ez = q->tz, dtx, dtz, dt, ux, uz, ix, iz, along, lat, gi;
    uint16_t wi = lb_map_wid(q->art ? 3 : 0, (unsigned)q->wid);
    const bot_weapon_caps *wc = wi < s_map.n_weapons ? &s_map.wcaps[wi] : NULL;
    if (q->tgt >= 0 && q->tgt < 10 && s_lb.trk[q->tgt].have) { ex = s_lb.trk[q->tgt].x; ey = s_lb.trk[q->tgt].y; ez = s_lb.trk[q->tgt].z; }
    dtx = ex - q->mx;
    dtz = ez - q->mz;
    dt = sqrt(dtx * dtx + dtz * dtz);
    ux = dt > 1.0 ? dtx / dt : 0.0;
    uz = dt > 1.0 ? dtz / dt : 1.0;
    ix = q->x - q->mx;
    iz = q->z - q->mz;
    along = ix * ux + iz * uz - dt; /* < 0: vor dem Ziel */
    lat = -ix * uz + iz * ux;
    gi = lb_ground(q->x, q->z);
    {
        double need_d = atan2(q->ty + q->aim_h - q->my, lb_maxd(sqrt((q->tx - q->mx) * (q->tx - q->mx) + (q->tz - q->mz) * (q->tz - q->mz)), 1.0));
        double need_b = need_d, apd = sqrt((q->ax - q->mx) * (q->ax - q->mx) + (q->az - q->mz) * (q->az - q->mz));
        double model = -9.0; /* Rohrmodell des Spiels (FUN_000CCB30): ballistisch Muendung -> Zielpunkt VT+0x300/+0x30C, Steilfeuer hoher Ast */
        if (wc && wc->gravity > 0.05 && wc->v_proj > 1.0)
            bot_ballistic_pitch(wc->v_proj, wc->gravity, sqrt((q->tx - q->mx) * (q->tx - q->mx) + (q->tz - q->mz) * (q->tz - q->mz)),
                                q->ty + q->aim_h - q->my, wc->indirect, &need_b);
        if (wc && wc->v_aim > 1.0 && (wc->aim_flat || wc->indirect)) {
            double X = apd, Y = q->ay - q->my, D = sqrt(X * X + Y * Y);
            if (wc->indirect) {
                uint16_t wj = lb_map_wid(q->art ? 3 : 0, (unsigned)q->wid);
                double amin = wj < s_map.n_weapons ? s_map.weapon[wj].aim_min : 0.0;
                Y += 100.0; /* Fall 0/4: Zielpunkt + 10000 cm */
                D = sqrt(X * X + Y * Y);
                if (D >= wc->r_max || D < amin) { X = D >= wc->r_max ? wc->r_max : amin; Y = 0.0; }
            }
            if (!bot_ballistic_pitch(wc->v_aim, wc->gravity, X, Y, wc->indirect, &model)) model = -9.0;
            (void)D;
        }
        HLOG_I("LOCBOT-SHOT B%d art=%d fl=%08X w=%d traj=%d cls=%d steil=%d flaeche=%d lock=%d botlock=%d tgt=%d t=%u flug=%u d_ziel=%.0f laengs=%+.0f quer=%+.0f "
               "h_boden=%+.1f h_ziel=%+.1f dmin=%.1f nick_ab=%+.3f arm=%+.3f rohr=%+.3f soll_gerade=%+.3f soll_ball=%+.3f zp_d=%.0f zp_h=%+.0f muz_h=%.1f nick_modell=%+.3f "
               "los_mz=%+.1f los_eye=%+.1f rumpf=%+.3f v=%.1f",
               q->owner, q->art, q->fl, q->wid, q->traj, wc ? wc->cls : -1, wc ? wc->indirect : -1, wc ? wc->area : -1, q->lock, (int)q->bot_lk, q->tgt,
               q->t0, tick - q->t0, dt, along, lat, q->y - gi, q->y - ey, q->dmin, q->lp, q->arm, q->brl, need_d, need_b, apd,
               q->ay - (q->ty + q->aim_h), q->my - q->ty, model, q->los_mz, q->los_eye, q->hull_p, q->spd); /* W801: Gelaende ueber Muendung->Zielknoten / Auge->Zielknoten */
        if (q->n >= 2) { /* DIAG W808: Gier des Schusses gegen Ziel beim Abschuss / Ziel beim Einschlag (perfekter Vorhalt) / Arm; Tempo quer zur Linie */
            double b0 = atan2(q->tx - q->mx, q->tz - q->mz), b1 = atan2(ex - q->mx, ez - q->mz), lx0 = q->tx - q->mx, lz0 = q->tz - q->mz;
            double l0 = sqrt(lx0 * lx0 + lz0 * lz0), oq = l0 > 1.0 ? (q->ovx * lz0 - q->ovz * lx0) / l0 : 0.0, tq = l0 > 1.0 ? (q->tvx * lz0 - q->tvz * lx0) / l0 : 0.0;
            double ol = l0 > 1.0 ? (q->ovx * lx0 + q->ovz * lz0) / l0 : 0.0, tl = l0 > 1.0 ? (q->tvx * lx0 + q->tvz * lz0) / l0 : 0.0;
            HLOG_I("LOCBOT-AIM B%d t=%u w=%d art=%d lock=%d tgt=%d d0=%.0f flug=%u g_feuer=%+.4f g_einschlag=%+.4f g_arm=%+.4f v_quer=%+.1f v_laengs=%+.1f "
                   "t_quer=%+.1f t_laengs=%+.1f v1=%.0f fss=%d dy_min=%+.1f dh_min=%.1f ta0=%d ta1=%d thp0=%d thp1=%d",
                   q->owner, q->t0, q->wid, q->art, q->lock, q->tgt, l0, tick - q->t0, lb_wrap(q->ly - b0), lb_wrap(q->ly - b1), lb_wrap(q->ly - q->ayaw),
                   oq, ol, tq, tl, q->v1, q->fss, q->dy_min, q->dh_min, q->ta0, q->tgt >= 0 && q->tgt < 10 ? s_lb.trk[q->tgt].alive : -1, q->thp0,
                   q->tgt >= 0 && q->tgt < 10 ? s_lb.trk[q->tgt].hp : -1);
        }
        if (q->traj == 3 || q->traj == 8 || q->traj == 10) /* DIAG W733: Lenkung und Ende (Lenkraketen, Mehrfachraketen) */
            HLOG_I("LOCBOT-GM B%d w=%d art=%d traj=%d t=%u flug=%u flor=%08X flend=%08X dec=%d d_dec=%.0f chaff0=%d chaff_dec=%d lost=%d "
                   "d_lost=%.0f rng=%d hmin=%+.1f los_mz=%+.1f los_eye=%+.1f d_zp=%.0f h_zp=%+.1f laengs=%+.0f h_boden=%+.1f dmin=%.1f d_ziel=%.0f",
                   q->owner, q->wid, q->art, q->traj, q->t0, tick - q->t0, q->flor, q->flend, q->t_dec ? (int)(q->t_dec - q->t0) : -1, q->d_dec,
                   q->chaff0, q->chaff_dec, q->t_lost ? (int)(q->t_lost - q->t0) : -1, q->d_lost, q->t_rng ? (int)(q->t_rng - q->t0) : -1,
                   q->hmin, q->los_mz, q->los_eye, sqrt((q->x - q->ax) * (q->x - q->ax) + (q->y - q->ay) * (q->y - q->ay) + (q->z - q->az) * (q->z - q->az)),
                   q->y - q->ay, along, q->y - gi, q->dmin, dt);
        /* DIAG W800: Flaechenwaffe (Zuender 4/7) - Sprengpunkt (letzte Lage) gegen jeden Gegner-VT nach der Spielregel FUN_000CF8F0 (waagrecht
         * < Waffe+0x18 und VT-Ursprung unter dem Sprengpunkt); im=Bitmaske der VTs in der Flaeche, ziel_dw/ziel_dh Abstand/Hoehe des Ziels,
         * alt=im Radius der alten KI-Annahme (Splitter 15 m x 0,7 + Trefferradius). Abgleich mit LOCBOT-HIT/-HITF: docs/belege/W800/w800_spl.py */
        if (wi < s_map.n_weapons && (s_map.weapon[wi].fuse == 4 || s_map.weapon[wi].fuse == 7) && s_map.weapon[wi].burst_r > 1.0 &&
            q->owner >= 0 && q->owner < BOT_MAX_VT) {
            const bot_weapon_data *wd = &s_map.weapon[wi];
            int j, n_in = 0, n_near = 0, side = s_world.vt[q->owner].side;
            unsigned im = 0;
            double zdw = -1.0, zdh = 0.0;
            for (j = 0; j < 10 && j < BOT_MAX_VT; j++) {
                double dw, dh;
                if (!s_world.vt[j].present || !s_world.vt[j].alive || s_world.vt[j].side == side || !s_lb.trk[j].have) continue;
                dw = sqrt((s_lb.trk[j].x - q->x) * (s_lb.trk[j].x - q->x) + (s_lb.trk[j].z - q->z) * (s_lb.trk[j].z - q->z));
                dh = s_lb.trk[j].y - q->y;
                if (dw < wd->burst_r && dh < 0.0) { im |= 1u << j; n_in++; }
                if (dw < wd->burst_r) n_near++;
                if (j == q->tgt) { zdw = dw; zdh = dh; }
            }
            HLOG_I("LOCBOT-SPL B%d w=%d art=%d fuse=%d R=%.0f dmin=%d dmg=%d lock=%d tgt=%d t=%u flug=%u h_boden=%+.1f ziel_dw=%.0f ziel_dh=%+.1f "
                   "im=%03X n_im=%d n_nah=%d alt=%d fss=%d tv=%.1f tvq=%.1f d_ziel=%.0f laengs=%+.0f quer=%+.0f",
                   q->owner, q->wid, q->art, wd->fuse, wd->burst_r, wd->dmg_min, (int)wd->damage, q->lock, q->tgt, q->t0, tick - q->t0, q->y - gi, zdw, zdh,
                   im, n_in, n_near, zdw >= 0.0 && zdw < 0.7 * 15.0 + 9.0, q->fss, q->tv, q->tvq, dt, along, lat);
        }
    }
}

/* DIAG W733: Gelaende ueber der Linie a -> b (Hoehenraster, Schritt 10 m), groesster Ueberstand in m (> 0 = verdeckt) */
static double lb_los_over(double ax, double ay, double az, double bx, double by, double bz)
{
    double dx = bx - ax, dz = bz - az, len = sqrt(dx * dx + dz * dz), best = -1e9;
    int n = (int)(len / 10.0), k;
    for (k = 1; k < n; k++) {
        double t = (double)k / (double)n, o = lb_ground(ax + dx * t, az + dz * t) - (ay + (by - ay) * t);
        if (o > best) best = o;
    }
    return n > 1 ? best : -1e9;
}

static void lb_shotdiag(u32 tick)
{
    u32 p = rd32(LB_PROJ_HEAD), cur[96];
    int ncur = 0, guard = 0, i, k;
    static int s_wdump;
    if (!s_wdump && rd32(LB_WTAB) && rd32(LB_WTAB + 4u)) { /* DIAG W733: Waffensaetze roh (0x54 B, nur Zahlen der Spieltabellen) */
        int blk;
        s_wdump = 1;
        for (blk = 0; blk < 2; blk++) {
            u32 tb = rd32(LB_WTAB + 4u * (u32)blk), cn = rd32(LB_WCNT + 4u * (u32)blk), w;
            for (w = 0; w < cn && w < 40u; w++) {
                char hx[0x54 * 2 + 4];
                int o = 0;
                for (k = 0; k < 0x54; k++) o += _snprintf_s(hx + o, sizeof hx - (size_t)o, _TRUNCATE, "%02X", rd8(tb + w * 0x54u + (u32)k));
                HLOG_I("LOCBOT-WRAW blk=%d id=%u %s", blk, w, hx);
            }
        }
    }
    while (p >= 0x10000u && ncur < 96 && guard++ < 512) {
        u32 art = rd32(p + 8u), ow = rd32(p + 0x154u);
        unsigned os = ow >= 0x10000u ? rd16(ow + 0x92u) : 0xFFFFu;
        if ((rd32(p + 4u) & 1u) && art <= 3u && os < 10u) { /* auch Folge-Eintraege (Flag 0x2000, Art 2/3) - was nach dem Flugende kommt */
            lb_shot_t *q = NULL;
            double x = rdf(p + 0xB0u) / 100.0, y = rdf(p + 0xB4u) / 100.0, z = rdf(p + 0xB8u) / 100.0;
            cur[ncur++] = p;
            for (i = 0; i < s_nshot && !q; i++)
                if (s_shot[i].p == p) q = &s_shot[i];
            if (!q && s_nshot < 96) {
                u32 vt = lb_vt((int)os);
                lb_bot_t *b = lb_find((int)os);
                q = &s_shot[s_nshot++];
                memset(q, 0, sizeof *q);
                q->p = p;
                q->t0 = tick;
                q->owner = (int)os;
                q->art = (int)art;
                q->fl = rd32(p + 4u);
                q->wid = (int)rd16(p + 0xEu);
                q->traj = (int)rd16(p + 0x10u);
                q->lock = (int)(rd32(p + 0x28u) & 0xFFFFu);
                if (q->lock == 0xFFFF) q->lock = -1;
                q->mx = rdf(p + 0x5Cu) / 100.0;
                q->my = rdf(p + 0x60u) / 100.0;
                q->mz = rdf(p + 0x64u) / 100.0;
                q->x0 = x; q->y0 = y; q->z0 = z;
                q->arm = -rdf(vt + 0x278u); /* oben positiv */
                q->brl = -rdf(vt + (art ? 0x290u : 0x28Cu));
                q->ax = rdf(vt + (art ? 0x30Cu : 0x300u)) / 100.0;
                q->ay = rdf(vt + (art ? 0x310u : 0x304u)) / 100.0;
                q->az = rdf(vt + (art ? 0x314u : 0x308u)) / 100.0;
                q->tgt = b ? b->st.target : -1;
                q->bot_lk = (q->tgt >= 0 && q->lock == q->tgt) ? 1.0 : 0.0;
                q->tvt = (q->tgt >= 0 && q->tgt < BOT_MAX_VT) ? s_world.vt[q->tgt].type : -1;
                q->aim_h = (q->tvt >= 0 && q->tvt < s_map.n_vts) ? s_map.vcaps[q->tvt].aim_h : 0.0;
                if (q->tgt >= 0 && q->tgt < 10 && s_lb.trk[q->tgt].have) { q->tx = s_lb.trk[q->tgt].x; q->ty = s_lb.trk[q->tgt].y; q->tz = s_lb.trk[q->tgt].z; }
                else { q->tx = q->mx; q->ty = q->my; q->tz = q->mz; }
                q->fss = (int)((rd32(vt + 0x94u) >> 16) & 1u);
                q->hull_p = rdf(vt + 0x5B8u);
                q->spd = rdf(vt + 0x4DCu) / 3.6;
                q->ayaw = s_world.vt[os].aim_yaw; /* DIAG W808 */
                q->ta0 = q->tgt >= 0 && q->tgt < 10 ? s_lb.trk[q->tgt].alive : -1;
                q->thp0 = q->tgt >= 0 && q->tgt < 10 ? s_lb.trk[q->tgt].hp : -1;
                if (s_lb.trk[os].have) { q->ovx = s_lb.trk[os].vx; q->ovz = s_lb.trk[os].vz; }
                if (q->tgt >= 0 && q->tgt < 10 && s_lb.trk[q->tgt].have) { q->tvx = s_lb.trk[q->tgt].vx; q->tvz = s_lb.trk[q->tgt].vz; }
                if (q->tgt >= 0 && q->tgt < 10 && s_lb.trk[q->tgt].have) {
                    double lx = q->tx - q->mx, lz = q->tz - q->mz, ll = sqrt(lx * lx + lz * lz), vx = s_lb.trk[q->tgt].vx, vz = s_lb.trk[q->tgt].vz;
                    q->tv = sqrt(vx * vx + vz * vz);
                    q->tvq = ll > 1.0 ? fabs(vx * lz - vz * lx) / ll : 0.0;
                }
                q->dmin = 1e9;
                q->hmin = 1e9;
                q->chaff0 = q->lock >= 0 && q->lock < 10 ? (int)(int16_t)rd16(lb_vt(q->lock) + 0x2FCu) : -1;
                q->los_mz = lb_los_over(q->mx, q->my, q->mz, q->tx, q->ty + q->aim_h, q->tz);
                {
                    int st = s_world.vt[os].type;
                    double eh = st >= 0 && st < s_map.n_vts ? s_map.vcaps[st].eye_h : 0.0;
                    q->los_eye = s_lb.trk[os].have ? lb_los_over(s_lb.trk[os].x, s_lb.trk[os].y + eh, s_lb.trk[os].z, q->tx, q->ty + q->aim_h, q->tz) : -1e9;
                }
            }
            if (q) { /* W733: Flags im Flug */
                u32 f = rd32(p + 4u);
                double g = y - lb_ground(x, z);
                q->flor |= f;
                q->flend = f;
                if (g < q->hmin) q->hmin = g;
                if ((f & 0x10000000u) && !q->t_dec) {
                    q->t_dec = tick;
                    q->d_dec = rdf(p + 0x50u) / 100.0;
                    q->chaff_dec = q->lock >= 0 && q->lock < 10 ? (int)(int16_t)rd16(lb_vt(q->lock) + 0x2FCu) : -1;
                }
                if ((f & 0x100000u) && !q->t_lost) { q->t_lost = tick; q->d_lost = rdf(p + 0x50u) / 100.0; }
                if ((f & 0x400000u) && !q->t_rng) q->t_rng = tick;
            }
            if (q) {
                if (q->n == 1) {
                    double h = sqrt((x - q->x0) * (x - q->x0) + (z - q->z0) * (z - q->z0));
                    q->lp = atan2(y - q->y0, lb_maxd(h, 1e-3));
                    q->ly = atan2(x - q->x0, z - q->z0); /* DIAG W808 */
                    q->v1 = sqrt(h * h + (y - q->y0) * (y - q->y0)) / BOT_TICK_S;
                }
                q->n++;
                q->x = x; q->y = y; q->z = z;
                if (q->tgt >= 0 && q->tgt < 10 && s_lb.trk[q->tgt].have) {
                    const lb_trk_t *t = &s_lb.trk[q->tgt];
                    double dx = x - t->x, dy = y - (t->y + q->aim_h), dz = z - t->z, d = sqrt(dx * dx + dy * dy + dz * dz);
                    if (d < q->dmin) { q->dmin = d; q->dy_min = dy; q->dh_min = sqrt(dx * dx + dz * dz); } /* W808: Hoehe/waagrecht am naechsten Punkt */
                }
            }
        }
        p = rd32(p + 0x1B4u);
    }
    for (i = 0; i < s_nshot;) {
        int alive = 0;
        for (k = 0; k < ncur && !alive; k++) alive = cur[k] == s_shot[i].p;
        if (alive) { i++; continue; }
        if (s_shot_log++ < 40000u && s_shot[i].n >= 1) lb_shot_end(&s_shot[i], tick);
        s_shot[i] = s_shot[--s_nshot];
    }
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

/* W890 CTC-Messung (nur Zaehler, Spielzustand; FUN_00017E00): Container Seite k = Objekt [LB_CONT0 + 4k], Traeger = VT+0xA0 Bit 18 (Seite 0)
 * bzw. Bit 17 (Seite 1). Eine Wertung setzt den Container an die Heimatbasis zurueck und senkt den Bestand der Container-Seite
 * [LB_SIDEPTS + 4k]; ohne Traeger kehrt er nach 2400 Ticks bzw. beim Zerstoeren selbst heim. */
/* W890 Conquest-Messung (nur Zaehler, Spielzustand): Besitzerwechsel je Basis (Satz +0 Besitzer: 0/1, sonst neutral) */
static void lb_cq_track(void)
{
    int j, nb = (int)rd32(LB_NBASE);
    if (s_lb.mode != 0 || nb <= 0) return;
    for (j = 0; j < nb && j < BOT_MAX_BASES; j++) {
        u32 o = rd32(LB_BASE0 + (u32)j * 0x4Cu);
        int own = o <= 1u ? (int)o : -1;
        u32 rec = LB_BASE0 + (u32)j * 0x4Cu, hd = rd32(rec + 0x04u);
        int hold = hd <= 1u ? (int)hd : -1;
        if (!s_lb.cq_have) /* W893: Basen zu Missionsbeginn (Wert, Kassen-Seite, Radius, gesperrt; nur Zahlen) */
            HLOG_I("LOCBOT-CQ: Basis %d Besitzer %d Kasse %d Wert %d Radius %.0f gesperrt %u Rang %d", j, own, hold, (int)rd32(rec + 0x34u),
                   rdf(rec + 0x08u) / 100.0, rd32(rec + 0x38u) & 1u, (int)rd32(rec + 0x40u));
        if (s_lb.cq_have && own != s_lb.cq_own[j]) {
            if (own >= 0) s_lb.cq_take[own]++;
            else s_lb.cq_lost++;
        }
        if (s_lb.cq_have && hold != s_lb.cq_hold[j] && hold >= 0) { s_lb.cq_wtake[hold]++; s_lb.cq_wsum[hold] += rd32(rec + 0x34u); } /* W893 */
        { /* W893: Fortschritt je Seite, Abbrueche nach Ursache (nur Zaehler, Spielzustand und Spur) */
            int p, sd, pm[2] = { 0, 0 }, pb[2] = { -1, -1 };
            u32 mask = rd32(LB_MASK);
            u32 ob = rd32(rec + 0x48u);
            double r = rdf(rec + 0x08u) / 100.0, bx = ob ? rdf(ob + 0xCu) / 100.0 : 1e9, bz = ob ? rdf(ob + 0x14u) / 100.0 : 1e9;
            for (p = 0; p < 10; p++) {
                int pr = (int)rd32(rec + 0x0Cu + 4u * (u32)p);
                if (!(mask >> p & 1u)) continue;
                sd = (int)(rd16(lb_vt(p) + 0x8Cu) & 1u);
                if (pr > pm[sd]) { pm[sd] = pr; pb[sd] = p; }
            }
            for (sd = 0; sd < 2 && s_lb.cq_have; sd++) {
                if (pm[sd] > 0) s_lb.cq_prog_t[sd]++;
                if (s_lb.cq_pm[j][sd] >= 100 && pm[sd] == 0) {
                    int why = 2, q;
                    for (q = 0; q < 10; q++) {
                        const lb_trk_t *t = &s_lb.trk[q];
                        if ((mask >> q & 1u) && t->have && t->alive && (int)(rd16(lb_vt(q) + 0x8Cu) & 1u) != sd &&
                            (t->x - bx) * (t->x - bx) + (t->z - bz) * (t->z - bz) < r * r) why = 0;
                    }
                    if (why && s_lb.cq_pb[j][sd] >= 0 && !s_lb.trk[s_lb.cq_pb[j][sd]].alive) why = 1;
                    s_lb.cq_abort[sd][why]++;
                }
                s_lb.cq_pm[j][sd] = pm[sd];
                s_lb.cq_pb[j][sd] = pb[sd];
            }
        }
        s_lb.cq_own[j] = own;
        s_lb.cq_hold[j] = hold;
    }
    if (!s_lb.cq_have) HLOG_I("LOCBOT-CQ: Start Basen %d Kasse %d/%d", nb, (int)rd32(LB_SIDEPTS), (int)rd32(LB_SIDEPTS + 4u));
    s_lb.cq_have = 1;
    for (j = 0; j < s_lb.n + (s_lb.pl_on ? 1 : 0); j++) { /* W893: je Bot Rolle und Ticks im Radius (eigener Fortschritt > 0) */
        lb_bot_t *b = j < s_lb.n ? &s_lb.b[j] : &s_lb.pb;
        int k;
        if (!b->inited || b->slot < 0 || b->slot > 9) continue;
        if (b->st.cq_role >= 0 && b->st.cq_role < 4) b->kpi.cq_role[b->st.cq_role]++;
        for (k = 0; k < nb && k < BOT_MAX_BASES; k++)
            if ((int)rd32(LB_BASE0 + (u32)k * 0x4Cu + 0x0Cu + 4u * (u32)b->slot) > 0) { b->kpi.cq_in++; break; }
    }
}

/* DIAG W890 (loc_bots_diag, CTC): Greifen - Lage des Bots am Container, Manipulator-Zustand, Hand (Knochen der Arm-Figur wie FUN_0008EEE0: Strahl
 * von +0x6D0 nach Knochen +0xB40 (lokal 0/0/200 cm), Index [0x306A6C]) und letzter Strahltreffer [0x57BA8A]/[0x57BA88]. Nur Log. */
static unsigned s_mp_log;
double bot_ground(const bot_map *m, double x, double z); /* bot_sense.c (nur DIAG) */
static void lb_manip_diag(const lb_bot_t *b, const bot_cmd *cmd, u32 k)
{
    const bot_vt *me = &s_world.vt[b->slot];
    u32 vt = lb_vt(b->slot), arm = rd32(vt + 0x75Cu), bones = arm ? rd32(arm + 0x50u) : 0u, v = rd32(0x306A6Cu) & 7u;
    int j, best = -1;
    double bd = 60.0;
    if (!s_mp_log) { s_mp_log = 1; HLOG_I("LOCBOT-MANIP: Diag diag=%d mode=%d n=%d", g_cfg.loc_bots_diag, s_lb.mode, s_world.n_containers); }
    if (!g_cfg.loc_bots_diag || s_lb.mode != 2 || s_mp_log > 60000u) return;
    if ((k % 3u) != 0u && !bot_cmd_button(cmd, BOT_BTN_FIRE_SUB) && !bot_cmd_button(cmd, BOT_BTN_MANIP) && rd32(vt + 0x1BCu) == 0u) return;
    for (j = 0; j < s_world.n_containers && j < BOT_MAX_CONTAINERS; j++) {
        double dx = s_world.container[j].pos.x - me->pos.x, dz = s_world.container[j].pos.z - me->pos.z, d = sqrt(dx * dx + dz * dz);
        if (d < bd) { bd = d; best = j; }
    }
    if (best < 0) return;
    s_mp_log++;
    {
        const bot_container *ct = &s_world.container[best];
        double hx = 0, hy = 0, hz = 0, ex = 0, ey = 0, ez = 0;
        if (bones) {
            u32 o = bones + 0x6D0u + v * 0x40u, m = bones + 0xB40u + (v + 4u) * 0x40u;
            hx = rdf(o) / 100.0; hy = rdf(o + 0x4u) / 100.0; hz = rdf(o + 0x8u) / 100.0; /* Strahl-Ursprung (Vektor) */
            ex = (rdf(m + 0x30u) + 200.0 * rdf(m + 0x20u)) / 100.0; ey = (rdf(m + 0x34u) + 200.0 * rdf(m + 0x24u)) / 100.0;
            ez = (rdf(m + 0x38u) + 200.0 * rdf(m + 0x28u)) / 100.0;
        }
        HLOG_I("LOCBOT-MANIP B%d k=%u c%d d=%.2f vt=%.2f/%.2f/%.2f yaw=%.3f aimyaw=%.3f aimp=%.3f c=%.2f/%.2f/%.2f on=%u arm=%d grip=%d obj=%d a0=%x "
               "f278=%.3f f364=%.3f f5b8=%.3f hand=%.2f/%.2f/%.2f end=%.2f/%.2f/%.2f hit=%u/%u btn=%d%d typ=%u sp=%.2f car=%d try=%u tog=%u mpc=%d gv=%.2f gc=%.2f p1c8=%.3f p1d0=%.3f ang=%.3f reach=%.1f h1fc=%.1f tgt=%.2f/%.2f/%.2f aim=%d lamp=%u", b->slot, k, best, bd,
               me->pos.x, me->pos.y, me->pos.z, me->hull_yaw, me->aim_yaw, s_world.own.aim_pitch, ct->pos.x, ct->pos.y, ct->pos.z,
               (rd32(vt + 0x94u) >> 15) & 1u, (int)rd32(vt + 0x1B8u), (int)rd32(vt + 0x1BCu), (int)(int16_t)rd16(vt + 0x1C4u),
               (rd32(vt + 0xA0u) >> 17) & 3u, rdf(vt + 0x278u), rdf(vt + 0x364u), rdf(vt + 0x5B8u), hx, hy, hz, ex, ey, ez,
               rd16(0x57BA8Au), rd16(0x57BA88u), bot_cmd_button(cmd, BOT_BTN_MANIP), bot_cmd_button(cmd, BOT_BTN_FIRE_SUB), rd16(vt + 0x88u),
               sqrt(me->vel.x * me->vel.x + me->vel.z * me->vel.z), ct->carrier, b->st.ctr.mp_try, b->st.ctr.mp_toggle, b->st.mp_cont,
               bot_ground(&s_map, me->pos.x, me->pos.z), bot_ground(&s_map, ct->pos.x, ct->pos.z), rdf(vt + 0x1C8u), rdf(vt + 0x1D0u),
               rdf(vt + 0x1D4u), rdf(vt + 0x200u), rdf(vt + 0x1FCu), rdf(vt + 0x1F0u) / 100.0, rdf(vt + 0x1F4u) / 100.0, rdf(vt + 0x1F8u) / 100.0,
               (int)rd32(vt + 0x1C0u), (rd32(vt + 0x98u) >> 20) & 3u);
    }
}

static void lb_ctc_track(void)
{
    u32 mask = rd32(LB_MASK), ot = rd32(LB_OBJT);
    int k, j;
    if (s_lb.mode != 2 || !ot) return;
    for (k = 0; k < 2; k++) {
        u32 idx = rd32(LB_CONT0 + 4u * (u32)k);
        double x, y, z, dh;
        int car = -1, stock = (int)rd32(LB_SIDEPTS + 4u * (u32)k);
        if (idx > 4096u) continue;
        x = rdf(ot + idx * 0x60u + 0xCu) / 100.0;
        y = rdf(ot + idx * 0x60u + 0x10u) / 100.0;
        z = rdf(ot + idx * 0x60u + 0x14u) / 100.0;
        for (j = 0; j < 10 && car < 0; j++)
            if ((mask >> j & 1u) && (rd32(lb_vt(j) + 0xA0u) & (k ? 0x20000u : 0x40000u))) car = j;
        if (!s_lb.ctc[k].have) {
            s_lb.ctc[k].have = 1; s_lb.ctc[k].carrier = -1; s_lb.ctc[k].stock = stock;
            s_lb.ctc[k].hx = x; s_lb.ctc[k].hy = y; s_lb.ctc[k].hz = z;
            HLOG_I("LOCBOT-CTC: Start Container %d Objekt %u bei %.0f/%.0f/%.0f, Heimatbasis %d, Bestand %d", k, idx, x, y, z,
                   (int)rd32(LB_CTC_HOME + 4u * (u32)k), stock);
        }
        dh = sqrt((x - s_lb.ctc[k].hx) * (x - s_lb.ctc[k].hx) + (z - s_lb.ctc[k].hz) * (z - s_lb.ctc[k].hz));
        if (car != s_lb.ctc[k].carrier) {
            int old = s_lb.ctc[k].carrier;
            if (old >= 0) {
                lb_bot_t *ob = lb_find(old);
                int capd = stock < s_lb.ctc[k].stock;
                if (capd) { s_lb.ctc[k].cap++; if (ob) ob->kpi.ctc_cap++; }
                else {
                    s_lb.ctc[k].drop++;
                    if (!s_lb.trk[old].alive) {
                        int att = (int)(rd16(lb_vt(old) + 0x18Cu) & 0xFFFFu);
                        lb_bot_t *ab = (att >= 0 && att < 10 && att != old) ? lb_find(att) : NULL;
                        s_lb.ctc[k].kill++;
                        if (ab) ab->kpi.ctc_ckill++;
                    }
                }
                HLOG_I("LOCBOT-CTC: Container %d %s durch Platz %d (Seite %d) Tick %u bei %.0f/%.0f, %.0f m von daheim, Bestand %d -> %d", k,
                       capd ? "gewertet" : "fallen gelassen", old, (int)(rd16(lb_vt(old) + 0x8Cu) & 1u), rd32(LB_TICK), x, z, dh,
                       s_lb.ctc[k].stock, stock);
            }
            if (car >= 0) {
                lb_bot_t *nb = lb_find(car);
                int en = (int)(rd16(lb_vt(car) + 0x8Cu) & 1u) != k;
                s_lb.ctc[k].pick[en]++;
                if (nb) { if (en) nb->kpi.ctc_pick_e++; else nb->kpi.ctc_pick_o++; }
                HLOG_I("LOCBOT-CTC: Container %d aufgenommen von Platz %d (%s) Tick %u, %.0f m von daheim", k, car, en ? "Gegner" : "eigene Seite",
                       rd32(LB_TICK), dh);
            }
            s_lb.ctc[k].carrier = car;
        }
        if (car >= 0) {
            lb_bot_t *cb = lb_find(car);
            s_lb.ctc[k].carry[(int)(rd16(lb_vt(car) + 0x8Cu) & 1u) != k]++;
            if (cb) cb->kpi.ctc_carry++;
        }
        if (car < 0 && dh > 30.0) s_lb.ctc[k].away_t++;
        if (s_lb.ctc[k].away && car < 0 && dh <= 30.0 && stock == s_lb.ctc[k].stock) s_lb.ctc[k].ret++;
        s_lb.ctc[k].away = car < 0 && dh > 30.0;
        s_lb.ctc[k].stock = stock;
        s_lb.ctc[k].x = x; s_lb.ctc[k].y = y; s_lb.ctc[k].z = z;
        for (j = 0; j < s_lb.n + (s_lb.pl_on ? 1 : 0); j++) { /* Naehe je Bot */
            lb_bot_t *b = j < s_lb.n ? &s_lb.b[j] : &s_lb.pb;
            const lb_trk_t *t = &s_lb.trk[b->slot];
            double d;
            if (!t->have || !t->alive) continue;
            d = sqrt((t->x - x) * (t->x - x) + (t->z - z) * (t->z - z));
            if (d <= 150.0) { if (b->side == k) b->kpi.ctc_near_own++; else b->kpi.ctc_near_enemy++; }
            if (car >= 0 && b->side == k && car != b->slot && s_lb.trk[car].have) { /* mein Container beim Gegner: Abstand zum Traeger */
                double dc = sqrt((t->x - s_lb.trk[car].x) * (t->x - s_lb.trk[car].x) + (t->z - s_lb.trk[car].z) * (t->z - s_lb.trk[car].z));
                if (dc <= 300.0) b->kpi.ctc_near_ecar++;
            }
            if (b->inited && b->st.ctc_role >= 0 && b->st.ctc_role < 8 && b->side == k) b->kpi.ctc_role[b->st.ctc_role]++;
        }
    }
}

/* W918 Block 9 DIAG Gefechtslabor (loc_bots_duel = D m, nur Labor; Standard aus): kurze Gefechte statt ganzer Partien. Phase 0: alle Bots fahren
 * ohne Feuer auf den naechsten Gegner zu (bot_lab_duel_hold, bot_core.c), bis zwei Gegner D m nahe sind (oder 240 s ohne Annaeherung); Phase 1:
 * Gefecht ab Freigabe bis eine Seite ausgeschaltet ist oder loc_bots_duel_t s vergangen sind; dann einmal die Zeile LOCBOT-DUEL. Sieger: die Seite
 * mit Gegnern ausgeschaltet, nach Zeit die mit dem groesseren Rest-LP-Anteil (Unterschied >= 2 %, sonst -1). Schaden = LP-Verlust je Seite seit
 * der Freigabe (ein Abschuss zaehlt die LP bei Freigabe). Schuss-Ticks = Ticks mit sinkendem Magazin (lb_track). Nur Lesen und der Haltewert.
 * W918 Block 10: loc_bots_duel_cq=2 = Start auf der Basisfahrt - Phase 0 ohne Halten (Rollen, Basisfahrt, Feuer wie im Spiel), Freigabe beim ersten
 * Abstand < D m (spaetestens 420 s); misst das erste Gefecht so, wie es aus der Basisfahrt entsteht (Begleitung, Querversatz).
 * W918 Block 12: loc_bots_duel_cq=3 = wie 2, Freigabe beim ersten Treffer (D unbenutzt). */
static void lb_duel(u32 tick)
{
    int j, n[2] = {0, 0}, al[2] = {0, 0};
    int hold = g_cfg.loc_bots_duel_cq < 2; /* W918 Block 10: loc_bots_duel_cq=2 = Start auf der Basisfahrt (normales Spiel bis zur Freigabe, kein Halten) */
    double dmin = 1e18;
    if (s_lb.mode != 0 || s_lb.duel.ph >= 2) { bot_lab_duel_hold = 0; return; }
    for (j = 0; j < 10; j++) {
        const lb_trk_t *t = &s_lb.trk[j];
        u32 vj = lb_vt(j);
        int sd, k;
        if (!t->have) continue;
        sd = (int)(rd16(vj + 0x8Cu) & 1u);
        n[sd]++;
        if (t->alive) al[sd]++;
        if (!t->alive || s_lb.duel.ph) continue;
        for (k = 0; k < 10; k++) {
            const lb_trk_t *u = &s_lb.trk[k];
            double dx, dz;
            if (!u->have || !u->alive || (int)(rd16(lb_vt(k) + 0x8Cu) & 1u) == sd) continue;
            dx = u->x - t->x; dz = u->z - t->z;
            if (dx * dx + dz * dz < dmin) dmin = dx * dx + dz * dz;
        }
    }
    if (s_lb.duel.ph == 0) {
        int hit = 0, pre[10];
        if (!al[0] || !al[1]) { bot_lab_duel_hold = hold; return; }
        if (!s_lb.duel.t0) s_lb.duel.t0 = tick;
        dmin = sqrt(dmin);
        /* W918 Block 12: loc_bots_duel_cq=3 = Start auf der Basisfahrt wie 2, Freigabe aber beim ersten Treffer (erster LP-Verlust eines Bots,
         * spaetestens 420 s); die LP vor dem Treffer gelten als Ausgangswert, der erste Treffer zaehlt also mit */
        for (j = 0; j < 10; j++) {
            const lb_trk_t *t = &s_lb.trk[j];
            pre[j] = s_lb.duel.hpc[j] > 0 ? s_lb.duel.hpc[j] : t->hp;
            if (g_cfg.loc_bots_duel_cq >= 3 && t->have && t->alive) {
                if (s_lb.duel.hpc[j] > 0 && t->hp < s_lb.duel.hpc[j]) hit = 1;
                s_lb.duel.hpc[j] = t->hp;
            }
        }
        if (g_cfg.loc_bots_duel_cq >= 3 ? (!hit && tick - s_lb.duel.t0 < 420u * 20u)
                                        : (dmin > (double)g_cfg.loc_bots_duel && tick - s_lb.duel.t0 < (hold ? 240u : 420u) * 20u)) {
            bot_lab_duel_hold = hold;
            return;
        }
        s_lb.duel.ph = 1;
        s_lb.duel.rel = tick;
        s_lb.duel.rdist = dmin;
        s_lb.duel.relby = g_cfg.loc_bots_duel_cq >= 3 ? !hit : dmin > (double)g_cfg.loc_bots_duel;
        s_lb.duel.first_side = -1;
        for (j = 0; j < 10; j++) {
            const lb_trk_t *t = &s_lb.trk[j];
            s_lb.duel.in[j] = t->have && t->alive;
            s_lb.duel.side[j] = (int)(rd16(lb_vt(j) + 0x8Cu) & 1u);
            s_lb.duel.hp0[j] = s_lb.duel.hpc[j] = g_cfg.loc_bots_duel_cq >= 3 ? pre[j] : t->hp;
        }
        HLOG_I("LOCBOT-DUEL: Freigabe d=%d t=%u anfahrt=%u abstand=%.0f n=%d/%d zeit=%d basisfahrt=%d", g_cfg.loc_bots_duel, tick,
               tick - s_lb.duel.t0, dmin, al[0], al[1], s_lb.duel.relby, !hold);
    }
    bot_lab_duel_hold = 0;
    {
        int left[2] = {0, 0}, dead[2] = {0, 0}, hp0[2] = {0, 0}, rest[2] = {0, 0}, win = -1, sd;
        u32 dur = tick - s_lb.duel.rel, lim = (u32)(g_cfg.loc_bots_duel_t > 0 ? g_cfg.loc_bots_duel_t : 90) * 20u;
        for (j = 0; j < 10; j++) {
            const lb_trk_t *t = &s_lb.trk[j];
            if (!s_lb.duel.in[j]) continue;
            sd = s_lb.duel.side[j];
            if (!s_lb.duel.dead[j] && (!t->have || !t->alive)) {
                s_lb.duel.dead[j] = 1;
                if (!s_lb.duel.first) { s_lb.duel.first = tick - s_lb.duel.rel; s_lb.duel.first_side = sd; }
            }
            if (!s_lb.duel.dead[j]) {
                if (t->hp < s_lb.duel.hpc[j]) s_lb.duel.hpc[j] = t->hp;
                s_lb.duel.alive_t[sd]++;
                if (t->fired) s_lb.duel.fire[sd]++;
                left[sd]++;
            } else dead[sd]++;
            hp0[sd] += s_lb.duel.hp0[j];
            rest[sd] += s_lb.duel.dead[j] ? 0 : (s_lb.duel.hpc[j] > 0 ? s_lb.duel.hpc[j] : 0);
        }
        if (left[0] && left[1] && dur < lim) return;
        if (!left[0] && left[1]) win = 1;
        else if (!left[1] && left[0]) win = 0;
        else if (left[0] && left[1]) {
            double f0 = hp0[0] > 0 ? (double)rest[0] / hp0[0] : 0.0, f1 = hp0[1] > 0 ? (double)rest[1] / hp0[1] : 0.0;
            win = f0 - f1 >= 0.02 ? 0 : f1 - f0 >= 0.02 ? 1 : -1;
        }
        s_lb.duel.ph = 2;
        HLOG_I("LOCBOT-DUEL: Ende d=%d grund=%s sieg=%d dauer=%u erst=%d erstseite=%d abstand=%.0f zeit=%d n=%d/%d tot=%d/%d lp=%d/%d:%d/%d "
               "schaden=%d/%d feuer=%u/%u:%u/%u",
               g_cfg.loc_bots_duel, (left[0] && left[1]) ? "zeit" : "aus", win, dur, s_lb.duel.first ? (int)s_lb.duel.first : -1,
               s_lb.duel.first_side, s_lb.duel.rdist, s_lb.duel.relby, left[0] + dead[0], left[1] + dead[1], dead[0], dead[1], rest[0], hp0[0],
               rest[1], hp0[1], hp0[0] - rest[0], hp0[1] - rest[1], s_lb.duel.fire[0], s_lb.duel.alive_t[0], s_lb.duel.fire[1],
               s_lb.duel.alive_t[1]);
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
            /* W732: Sprungschutz (Neustart/Teleport) erst ab 80 m/s - die alte Grenze 30 m/s verwarf jede schnellere Fahrt (5. Gang 46,8 m/s,
             * LOC_BOT §5.2; Gangprobe W732: alle schnellen VTs "standen" bei 29,7-30,0 m/s), die KI sah ihr Tempo nie darueber */
            if (dx * dx + dz * dz >= LB_VJUMP * LB_VJUMP * dt * dt) t->hn = 0; /* Sprung: Fenster neu, Tempo bleibt */
            else {
                int q, e, best = -1, ba = 0;
                t->vx = dx / dt; /* Tempo je Tick, falls kein Fenster vorhanden */
                t->vz = dz / dt;
                for (q = 0; q < t->hn; q++) { /* aelteste Lage bis LB_VWIN Ticks zurueck, sonst die juengste */
                    int a;
                    e = (t->hi - q + LB_VH) % LB_VH;
                    a = (int)(tick - t->hk[e]);
                    if (a < 1 || a > LB_VWIN + 2) continue;
                    if (best < 0 || (a <= LB_VWIN && (ba > LB_VWIN || a > ba)) || (ba > LB_VWIN && a < ba)) { best = e; ba = a; }
                }
                if (best >= 0) { dt = ba * BOT_TICK_S; dx = x - t->hx[best]; dz = z - t->hz[best]; }
                t->va = sqrt(dx * dx + dz * dz) / dt; /* gemitteltes Eigentempo fuer den Fahrer (bot_own.vavg) */
                /* W734: Weltbild-Tempo aller VTs ueber dasselbe Fenster (0,2 s) statt je Tick - die Lage springt je Tick (W732 26.2). W732 liess vel
                 * je Tick, weil das Ausparken das Zittern ineinander geschobener Nachbarn als Bewegung wertete; das Ausparken nimmt jetzt die
                 * Ortsaenderung ueber 0,5-1 s (bot_nav.c ally_v). Zwischenstand W732 w732d mit geglaettetem Weltbild: Treffer/min 1,77/1,75 statt
                 * 1,50/1,56 (Vorhalt auf ruhigeres Gegnertempo) */
                if (best >= 0) { t->vx = dx / dt; t->vz = dz / dt; }
            }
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
                    if (ab->last_fired_slot >= 0) ab->kpi.wd_d[lb_wslot_class(ab, ab->last_fired_slot)][ab->kpi.wd_lb] += (u32)d; /* W810 */
                    if (j == s_lb.me) s_lb.player_dmg += (u32)d;
                    if (vb) vb->kpi.dmg_taken += (u32)d;
                    if (g_cfg.loc_bots_projdiag == 2 && s_shot_log++ < 40000u) /* DIAG W733: weitere Verluste im selben Treffer (Salven, Zerleger) */
                        HLOG_I("LOCBOT-HITF B%d opfer=%d ziel=%d klasse=%d schaden=%d t=%u", att, j, ab->st.target,
                               ab->last_fired_slot >= 0 ? lb_wslot_class(ab, ab->last_fired_slot) : -1, d, tick);
                } else if (ab) {
                    double tx = x - s_lb.trk[att].x, tz = z - s_lb.trk[att].z, nose = rdf(o + 0x1Cu);
                    double ang = fabs(lb_wrap(bot_atan2(-tx, -tz) - nose)); /* Peilung Ziel->Schuetze gegen Nase */
                    ab->kpi.hits++;
                    if (ab->st.ord == BOT_ORD_ATTACK && ab->st.ord_leader >= 0 && ab->st.ord_tgt == j) ab->kpi.ord_hits++; /* W731 */
                    ab->kpi.hits_lk[ab->last_shot_lock & 1]++;
                    ab->kpi.hits_fss[ab->last_shot_fss & 1]++;
                    ab->kpi.dmg += (u32)d;
                    { double dd = sqrt(tx * tx + tz * tz); ab->kpi.band_hits[dd < 200.0 ? 0 : dd < 400.0 ? 1 : dd < 700.0 ? 2 : 3]++; }
                    if (ang > 2.0) ab->kpi.hits_rear++;
                    if (ab->last_fired_slot >= 0) ab->kpi.cls_hits[lb_wslot_class(ab, ab->last_fired_slot)]++;
                    if (ab->last_fired_slot >= 0) { /* W810: Waffe x Entfernung beim Treffer */
                        int wc = lb_wslot_class(ab, ab->last_fired_slot);
                        ab->kpi.wd_lb = lb_wd_band(sqrt(tx * tx + tz * tz));
                        ab->kpi.wd_h[wc][ab->kpi.wd_lb]++;
                        ab->kpi.wd_d[wc][ab->kpi.wd_lb] += (u32)d;
                    }
                    if (g_cfg.loc_bots_projdiag == 2 && s_shot_log++ < 40000u) /* DIAG W730: Treffer (Opfer, Ziel des Schuetzen, Klasse) */
                        HLOG_I("LOCBOT-HIT B%d opfer=%d ziel=%d klasse=%d lock=%d d=%.0f schaden=%d t=%u", att, j, ab->st.target,
                               ab->last_fired_slot >= 0 ? lb_wslot_class(ab, ab->last_fired_slot) : -1, ab->last_shot_lock & 1,
                               sqrt(tx * tx + tz * tz), d, tick);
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
        { /* W733: Chaff-Wurf (sichtbar: Leuchtkoerper fliegen 10 Ticks, dann Wolke) - der Vorrat VT+0x2F8 sinkt beim Wurf */
            int cn = (int)(int16_t)rd16(vt + 0x2F8u);
            if (t->have && cn < t->chaff_n) t->chaff_throw = tick;
            t->chaff_n = cn;
        }
        if (!t->have || tick <= t->tick || tick - t->tick >= 40u) t->hn = 0; /* W732: Luecke - Tempofenster neu */
        t->hi = (t->hi + 1) % LB_VH;
        t->hk[t->hi] = tick; t->hx[t->hi] = x; t->hz[t->hi] = z;
        if (t->hn < LB_VH) t->hn++;
        t->x = x; t->y = y; t->z = z; t->hp = hp; t->alive = alive; t->tick = tick; t->have = 1;
    }
    s_lb.trk_tick = tick;
    s_lb.trk_have = 1;
    if (g_cfg.loc_bots_duel > 0) lb_duel(tick); /* W918 Block 9 DIAG Gefechtslabor */
    lb_ctc_track(); /* W890 (nur Zaehler) */
    lb_cq_track();
    lb_proj_read();
    if (g_cfg.loc_bots_projdiag == 1) lb_projdiag(tick);
    else if (g_cfg.loc_bots_projdiag == 2) lb_shotdiag(tick); /* DIAG W730 */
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
        { /* W733: Chaff (sichtbar) - Wurf: Leuchtkoerper 10 Ticks im Flug, dann Wolke; VT+0x2FC zaehlt ab dem Aufplatzen 40 Ticks herunter
             * (FUN_000D3130, FUN_000CA680). Schutz bis Wurf + 50 Ticks bzw. Ende der Wolke */
            int ch = (int)(int16_t)rd16(vj + 0x2FCu), fl = t->chaff_throw ? 50 - (int)(s_lb.trk_tick - t->chaff_throw) : 0;
            ch = ch > 0 && ch <= 40 ? ch : 0;
            v->chaff = fl > ch && fl <= 50 ? fl : ch;
        }
    }
    if (o) {
        own->pos = w->vt[b->slot].pos;
        own->vel = w->vt[b->slot].vel;
        own->vavg = s_lb.trk[b->slot].va; /* W732 */
        own->vavg_ok = 1;
        own->hull_yaw = w->vt[b->slot].hull_yaw;
        own->aim_yaw = w->vt[b->slot].aim_yaw;
        own->aim_pitch = loc_arm_elev(rdf(vt + 0x278u)); /* W717: Hoehenwinkel des Arms (VT+0x278 positiv = nach unten) */
        /* W801 (#237): Abschuss-Nick des Spiels je Haupt-/Nebenwaffe = Rohr VT+0x28C/+0x290 (unten positiv) + VT+0x5B8 - FUN_0008E2B0 fuehrt das
         * Rohr je Tick hoechstens um Waffe+0x14 auf die Loesung nach, der Waffenwechsel (FUN_00090E90) faehrt es in die Wechselstellung (~0);
         * im Labor gleich dem Nick der ersten zwei Geschosslagen (LOCBOT-SHOT nick_ab = rohr + rumpf, K_m12) */
        own->shot_pitch[0] = loc_arm_elev(rdf(vt + 0x28Cu)) + rdf(vt + 0x5B8u);
        own->shot_pitch[1] = loc_arm_elev(rdf(vt + 0x290u)) + rdf(vt + 0x5B8u);
        own->shot_pitch_ok = 1;
        /* W890 Manipulator (FUN_0008EEE0/FUN_000B4410, KENTEUSH29 §5): Betrieb VT+0x94 Bit 15, Arm VT+0x1B8, Greifer-Automat VT+0x1BC; nur VT mit Arm
         * (VT+0x75C). Spielzustand des VT (in jedem Client gleich). */
        own->manip_ok = rd32(vt + 0x75Cu) != 0u;
        own->manip_on = (rd32(vt + 0x94u) >> 15) & 1u;
        own->arm = (int)rd32(vt + 0x1B8u);
        own->grip = (int)rd32(vt + 0x1BCu);
        own->manip_lamp = (int)((f98 >> 20) & 3u);
        own->manip_ang = rdf(vt + 0x1D4u);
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
                int p, ce = 0, co = 0;
                u32 hd = rd32(rec + 0x04u);
                for (p = 0; p < 10; p++) {
                    int pr = (int)rd32(rec + 0x0Cu + 4u * (u32)p);
                    if (pr < 0) pr = 0;
                    if (pr > 600) pr = 600;
                    if (p != b->slot && (int)(rd16(lb_vt(p) + 0x8Cu) & 1u) != b->side && pr > ce) ce = pr;
                    else if ((p == b->slot || (int)(rd16(lb_vt(p) + 0x8Cu) & 1u) == b->side) && pr > co) co = pr; /* W893 */
                    if (p == b->slot) w->base[w->n_bases].cap_me = pr;
                }
                w->base[w->n_bases].cap_enemy = ce > 600 ? 600 : ce;
                /* W893 (FUN_0002BB20): Wert +0x34, Kassen-Seite +0x04, Radius +0x08 (cm, 3D), gesperrt +0x38 Bit 0 */
                w->base[w->n_bases].cap_own = co;
                w->base[w->n_bases].value = (int)rd32(rec + 0x34u);
                w->base[w->n_bases].holder = hd <= 1u ? (int)hd : -1;
                w->base[w->n_bases].zone_r = rdf(rec + 0x08u) / 100.0;
                w->base[w->n_bases].locked = (int)(rd32(rec + 0x38u) & 1u);
            }
            w->n_bases++;
        }
        if (w->n_bases) w->valid |= BOT_W_BASES;
    } else if (s_lb.mode == 2) {
        /* W890 (#264, FUN_00017E00/FUN_00013150): Container Seite j = Objekt [LB_CONT0 + 4j], Traeger = VT mit VT+0xA0 Bit 18 (Seite 0) bzw. 17
         * (Seite 1), Heimat = Basis [LB_CTC_HOME + 4j], Bestand der Seite [LB_SIDEPTS + 4j]; gewertet wird an einer Basis mit Besitzer = Gegenseite
         * des Containers. Alles Spielzustand (auf allen Clients gleich). */
        u32 ot = rd32(LB_OBJT), nb = rd32(LB_NBASE);
        int k;
        for (j = 0; j < 2 && ot; j++) {
            u32 idx = rd32(LB_CONT0 + 4u * (u32)j), hb = rd32(LB_CTC_HOME + 4u * (u32)j), hob = hb < (u32)BOT_MAX_BASES && hb < nb ? rd32(LB_BASE0 + hb * 0x4Cu + 0x48u) : 0u;
            bot_container *ct = &w->container[w->n_containers];
            if (idx > 4096u || !hob) continue;
            ct->pos.x = rdf(ot + idx * 0x60u + 0xCu) / 100.0;
            ct->pos.y = rdf(ot + idx * 0x60u + 0x10u) / 100.0;
            ct->pos.z = rdf(ot + idx * 0x60u + 0x14u) / 100.0;
            ct->side = j;
            ct->carrier = -1;
            for (k = 0; k < 10; k++)
                if ((mask >> k & 1u) && (rd32(lb_vt(k) + 0xA0u) & (j ? 0x20000u : 0x40000u))) { ct->carrier = k; break; }
            if (ct->carrier >= 0 && w->vt[ct->carrier].present) w->vt[ct->carrier].carrying = j + 1;
            ct->home.x = rdf(hob + 0xCu) / 100.0;
            ct->home.y = rdf(hob + 0x10u) / 100.0;
            ct->home.z = rdf(hob + 0x14u) / 100.0;
            ct->stock = (int)rd32(LB_SIDEPTS + 4u * (u32)j);
            for (k = 0; k < (int)nb && k < BOT_MAX_BASES && ct->n_zone < BOT_CTC_ZONES; k++) {
                u32 rec = LB_BASE0 + (u32)k * 0x4Cu, ob = rd32(rec + 0x48u);
                if (!ob || rd32(rec) != (u32)(1 - j)) continue;
                ct->zone[ct->n_zone].x = rdf(ob + 0xCu) / 100.0;
                ct->zone[ct->n_zone].y = rdf(ob + 0x10u) / 100.0;
                ct->zone[ct->n_zone].z = rdf(ob + 0x14u) / 100.0;
                ct->n_zone++;
            }
            w->n_containers++;
        }
        if (w->n_containers == 2) w->valid |= BOT_W_CONTAINERS;
        if (g_cfg.loc_bots_ctc_swap && b->st.side == 0) /* TEST W890 (nur Labor): Seite 0 haelt den eigenen Container fuer den gegnerischen (Greifen am Start) */
            for (k = 0; k < w->n_containers; k++) w->container[k].side = 1 - w->container[k].side;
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
        if (b->st.target >= 0 && b->st.target < 10 && s_lb.trk[b->st.target].have && (b->st.seen & (1u << b->st.target))) {
            /* W810: Ticks mit Ziel in Sicht je mitgefuehrter Waffenklasse mit Munition und Abstand */
            double ddx = s_lb.trk[b->st.target].x - t->x, ddz = s_lb.trk[b->st.target].z - t->z;
            int wb = lb_wd_band(sqrt(ddx * ddx + ddz * ddz)), ws;
            u32 done_m = 0;
            for (ws = 0; ws < 6; ws++) {
                int wc = lb_wslot_class(b, ws);
                if (wc == BOT_WC_NONE || (w->own.slot[ws].mag <= 0 && w->own.slot[ws].reserve <= 0) || (done_m & (1u << wc))) continue;
                done_m |= 1u << wc;
                q->wd_t[wc][wb]++;
            }
            if (b->st.intent == BOT_INT_ATTACK || b->st.intent == BOT_INT_FLANK) q->wg_t[wb][lb_wd_band(b->st.eng_dist)]++;
            if ((b->st.intent == BOT_INT_ATTACK || b->st.intent == BOT_INT_FLANK) && b->st.eng_dist < sqrt(ddx * ddx + ddz * ddz) - 100.0) {
                double dd = fmax(sqrt(ddx * ddx + ddz * ddz), 1.0), vo = (t->vx * ddx + t->vz * ddz) / dd; /* Spur-Tempo in m/s */
                double vt = (s_lb.trk[b->st.target].vx * ddx + s_lb.trk[b->st.target].vz * ddz) / dd;
                q->wa_n[wb]++;
                q->wa_v[wb] += vo;
                q->wa_tv[wb] += vt;
                q->wa_slow[wb] += vo < 3.0;
            }
        }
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
        { /* W918 Gefecht: Stand, Querbewegung, Schaden je Gefechtsminute, Rueckzug bei wenig LP, Fokus (nur Zaehler aus Spur und Zustand) */
            u32 dg = q->dmg_taken - q->fg_dmg_prev;
            q->fg_dmg_prev = q->dmg_taken;
            q->es_n += b->st.es_on != 0;
            if (ct && b->st.target >= 0 && b->st.target < 10 && s_lb.trk[b->st.target].have) {
                const lb_trk_t *e = &s_lb.trk[b->st.target];
                double ex = e->x - t->x, ez = e->z - t->z, ed = fmax(sqrt(ex * ex + ez * ez), 1.0);
                double vr = (t->vx * ex + t->vz * ez) / ed, vl = fabs(t->vx * ez - t->vz * ex) / ed;
                double hmax = b->vt >= 0 && b->vt < s_map.n_vts ? s_map.vt[b->vt].hp : 0.0;
                int a2;
                q->fg_n++;
                if (b->st.intent >= 0 && b->st.intent < BOT_INT_COUNT) { q->fg_int[b->st.intent]++; q->fg_int_dmg[b->st.intent] += dg; }
                if (b->st.es_on) { q->fg_es[0]++; q->fg_es[1] += dg; }
                if (b->st.cq_role == 2 /* BOT_CQ_ESCORT */) { q->fg_es[2]++; q->fg_es[3] += dg; }
                q->fg_stand += v < 1.0;
                q->fg_lat10 += (u32)(vl * 10.0 + 0.5);
                q->fg_lathi += vl >= 3.0;
                q->fg_dmgin += dg;
                if (hmax > 0.0 && t->hp < 0.35 * hmax) {
                    q->fg_low++;
                    q->fg_lowret += b->st.intent == BOT_INT_RETREAT || vr <= -2.0;
                }
                if (fire) {
                    int foc = 0;
                    q->fg_fire++;
                    for (a2 = 0; a2 < s_lb.n + (s_lb.pl_on ? 1 : 0) && !foc; a2++) {
                        const lb_bot_t *o2 = a2 < s_lb.n ? &s_lb.b[a2] : &s_lb.pb;
                        foc = o2 != b && o2->side == b->side && o2->st.target == b->st.target && o2->kpi.ct_now && s_lb.trk[o2->slot].alive;
                    }
                    q->fg_focus += (u32)foc;
                }
            }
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
            { double dd = sqrt(dx * dx + dz * dz); q->band_shots[dd < 200.0 ? 0 : dd < 400.0 ? 1 : dd < 700.0 ? 2 : 3]++;
              if (ls >= 0) q->wd_s[lb_wslot_class(b, ls)][lb_wd_band(dd)]++; } /* W810 */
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
            if (gi != b->gp_gear) { /* DIAG W732: Beschleunigung nach dem Gangwechsel (alter Wechsel: Zeile, wenn 10 s erreicht) */
                if (b->sp_to >= 1 && k - b->sp_k0 >= 200u && b->sp_logn++ < 60u)
                    HLOG_I("LOCBOT-DIAG: Schalt B%d vt=%d vmax=%.1f %d->%d v0=%.1f v1=%.1f v3=%.1f v6=%.1f v10=%.1f", b->slot, b->vt,
                           s_map.vt[b->vt].v_max, b->sp_from, b->sp_to, b->sp_v[0], b->sp_v[1], b->sp_v[2], b->sp_v[3], b->sp_v[4]);
                b->sp_from = b->gp_gear;
                b->sp_to = gi;
                b->sp_k0 = k;
                b->sp_v[0] = v;
                b->sp_v[1] = b->sp_v[2] = b->sp_v[3] = b->sp_v[4] = -1.0;
                b->gp_gear = gi;
                b->gp_since = k;
            } else if (b->sp_to >= 1) {
                u32 dk = k - b->sp_k0;
                static const u32 at[5] = { 0u, 20u, 60u, 120u, 200u };
                int z;
                for (z = 1; z < 5; z++)
                    if (dk >= at[z] && b->sp_v[z] < 0.0) b->sp_v[z] = v;
            }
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
               "reloc=%u sw=%u stuck=%u unstuck=%u stuckmax=%.1f stuckev=%u dist=%.0f ammo0=%.0f ammohalf=%.0f ammo=%.0f eject=%u used=%.0f pw=%d lp=%d",
               final ? "Ende" : "Stand", b->slot, k >= s_lb.n, b->side, b->vt, b->arche, b->prof, b->n_take, b->n_gen, b->n_rep,
               b->n_stall, b->t_run, q->alive_ticks, c->shots_main, c->shots_sub, q->hits, q->dmg, q->kills, q->deaths,
               q->hits_taken, q->hits_rear, q->eng_n ? q->eng_sum / q->eng_n : 0.0, q->lockfar, c->holds_fire, c->evades, c->threats, c->dodges_proj,
               c->chaff, c->locks, c->flanks, c->relocations, c->switches, c->stuck, c->unstuck, q->stuck_max * BOT_TICK_S,
               q->stuck_ev, q->dist, q->ammo0, q->half_set ? q->ammo_half : -1.0, q->ammo_now, c->ejects, q->ammo_used, b->power,
               /* W738: Rest-LP in % am Ende (0 = zerstoert bzw. nicht im Spiel) */
               s_lb.trk[b->slot].alive && b->vt >= 0 && b->vt < s_map.n_vts && s_map.vt[b->vt].hp > 0.0
                   ? (int)(100.0 * (s_lb.trk[b->slot].hp <= 0 ? 0.0 : s_lb.trk[b->slot].hp >= s_map.vt[b->vt].hp ? 1.0
                                    : s_lb.trk[b->slot].hp / s_map.vt[b->vt].hp) + 0.5) : 0);
        /* W918: Gefecht je Bot (nur Zaehler): Ticks/Stand/Quertempo x 10/Quer >= 3 m/s, Schaden genommen im Gefecht, ausgeteilt/genommen gesamt,
         * Lenkwaffen auf mich (Geschosse/ausgewichen/getroffen), LP < 35 % im Gefecht/davon Rueckzug, Abzug/Fokus, Stellung vor >= 2 Gegnern
         * (Takte mit >= 2 in Reichweite / davon Deckung gegen den zweiten / offen vor >= 2 / Takte); W938: ohne schraeg= und lprueck= (w_strafe/w_lowret entfernt) */
        HLOG_I("LOCBOT-FIGHT: %s B%d s=%d p=%d kampf=%u stand=%u quer10=%u querhi=%u dmgin=%u dmg=%u/%u gm=%u/%u/%u low=%u/%u feuer=%u/%u deck=%u/%u/%u/%u",
               final ? "Ende" : "Stand", b->slot, b->side, b->prof, q->fg_n, q->fg_stand, q->fg_lat10, q->fg_lathi, q->fg_dmgin, q->dmg, q->dmg_taken,
               c->pv_gm[0], c->pv_gm[1], c->pv_gm[2], q->fg_low, q->fg_lowret, q->fg_fire, q->fg_focus, c->pq_two, c->pq_cov2, c->pq_open2, c->pq_n);
        { /* W918: Gefechts-Ticks und Schaden genommen je Absicht (BOT_INT_*) */
            char ai[300];
            char aw[160];
            int o = 0, z;
            for (z = 0; z < BOT_INT_COUNT; z++) o += _snprintf_s(ai + o, sizeof ai - (size_t)o, _TRUNCATE, "%s%u:%u", z ? "/" : "", q->fg_int[z], q->fg_int_dmg[z]);
            { /* W918 Block 7: Feuer-Halt "Ziel ausserhalb des Armbereichs" je Absicht */
                int oa = 0;
                for (z = 0; z < BOT_INT_COUNT; z++) oa += _snprintf_s(aw + oa, sizeof aw - (size_t)oa, _TRUNCATE, "%s%u", z ? ":" : "", c->aw_int[z]);
            }
            /* W918 Block 6: esk = Ticks mit Abschirmpunkt / Gefechts-Ticks:Schaden damit / Gefechts-Ticks:Schaden als Begleiter (W938: ohne das letzte
             * Feld "Takte Kampf ab Feindsicht" und ohne weg= - w_esc_eng/w_path_thr entfernt);
             * W918 Block 7: armaus = Feuer-Halt Ziel ausserhalb des Armbereichs je Absicht (BOT_INT_*) / davon in Fahrt / mit Ausrichtwunsch; armface = Ticks Kurs
             * zum Ziel abgelenkt (w_armface) / Weg versperrt / Ablenkung zu gross;
             * W938 Block 2: ohne sfw=, begl=, deckseite= (w_strafe, w_escfight, w_strafe_cov entfernt) */
            HLOG_I("LOCBOT-FIGHT2: %s B%d abs=%s schirm=%u/%u esk=%u/%u:%u/%u:%u armaus=%s/%u/%u armface=%u/%u/%u", final ? "Ende" : "Stand", b->slot, ai,
                   c->es_screen, c->es_plan,
                   q->es_n, q->fg_es[0], q->fg_es[1], q->fg_es[2], q->fg_es[3], aw, c->aw_mov, c->aw_face,
                   c->af_ticks, c->af_block, c->af_far);
        }
        if (s_lb.mode == 2) /* W890: CTC je Bot (nur Zaehler) */
            HLOG_I("LOCBOT-CTC: %s B%d s=%d auf_gegner=%u auf_eigen=%u getragen_s=%.1f gewertet=%u traeger_abschuss=%u am_eigenen_s=%.1f am_gegner_s=%.1f "
                   "am_gtraeger_s=%.1f rolle_s=%.1f/%.1f/%.1f/%.1f/%.1f/%.1f rolle=%d absicht=%d lage=%.0f/%.0f ziel=%.0f/%.0f greif_um=%u greif_griffe=%u greif_s=%.1f",
                   final ? "Ende" : "Stand", b->slot, b->side, q->ctc_pick_e, q->ctc_pick_o, q->ctc_carry * BOT_TICK_S, q->ctc_cap, q->ctc_ckill,
                   q->ctc_near_own * BOT_TICK_S, q->ctc_near_enemy * BOT_TICK_S, q->ctc_near_ecar * BOT_TICK_S, q->ctc_role[0] * BOT_TICK_S,
                   q->ctc_role[1] * BOT_TICK_S, q->ctc_role[2] * BOT_TICK_S, q->ctc_role[3] * BOT_TICK_S, q->ctc_role[4] * BOT_TICK_S,
                   q->ctc_role[5] * BOT_TICK_S, b->st.ctc_role, b->st.intent, s_lb.trk[b->slot].x, s_lb.trk[b->slot].z, b->st.goal.x, b->st.goal.z,
                   c->mp_toggle, c->mp_try, c->mp_ticks * BOT_TICK_S);
        if (s_lb.mode == 0 && s_lb.cq_have) /* W893: Conquest je Bot (nur Zaehler; Einnahmen = Zaehler des Spiels VT+0x874, FUN_0002BB20) */
            HLOG_I("LOCBOT-CQ: %s B%d s=%d einnahmen=%u im_radius_s=%.1f rolle_s=%.1f/%.1f/%.1f/%.1f rolle=%d basis=%d absicht=%d lage=%.0f/%.0f ziel=%.0f/%.0f",
                   final ? "Ende" : "Stand", b->slot, b->side, rd32(lb_vt(b->slot) + 0x874u), q->cq_in * BOT_TICK_S, q->cq_role[0] * BOT_TICK_S,
                   q->cq_role[1] * BOT_TICK_S, q->cq_role[2] * BOT_TICK_S, q->cq_role[3] * BOT_TICK_S, b->st.cq_role, b->st.cq_tgt - 1, b->st.intent,
                   s_lb.trk[b->slot].x, s_lb.trk[b->slot].z, b->st.goal.x, b->st.goal.z);
        if (g_cfg.loc_bots_diag && (c->mel_go | c->mel_strike | c->mel_away | c->mel_sel | c->mel_win[0])) /* DIAG W805 (nur Labor): Nahkampf je Bot */
            HLOG_I("LOCBOT-MLC: %s B%d anfahrt=%u schlag=%u aus_anfahrt=%u abbruch=%u/%u/%u/%u/%u/%u/%u anfahrt_s=%.1f abstand_s=%.1f gewaehlt_s=%.1f fenster_s=%.1f gedreht_s=%.1f gezielt_s=%.1f",
                   final ? "Ende" : "Stand", b->slot, c->mel_go, c->mel_strike, c->mel_strike_go, c->mel_abort[0], c->mel_abort[1], c->mel_abort[2],
                   c->mel_abort[3], c->mel_abort[4], c->mel_abort[5], c->mel_abort[6], c->mel_ticks * BOT_TICK_S, c->mel_away * BOT_TICK_S, c->mel_sel * BOT_TICK_S,
                   c->mel_win[0] * BOT_TICK_S, c->mel_win[1] * BOT_TICK_S, c->mel_win[2] * BOT_TICK_S);
        if (g_cfg.loc_bots_diag && (c->ord_n[1] | c->ord_n[2] | c->ord_n[3] | c->ord_n[4])) /* DIAG W731 (nur Labor): Befehle, Formation, Wirkung */
            HLOG_I("LOCBOT-COMM: %s B%d Befehle B/A/D/DIS %u/%u/%u/%u beendet %u; Ticks ohne/B/A/D/DIS %u/%u/%u/%u/%u; Formationsabstand %.0f m (n=%u); "
                   "Fuehrerabstand %.0f m; Stau %.1f s, Gedraenge %.1f s; Punkt %u/%u/%u/%u; Wirkung B %u x %.1f s, A %u x %.1f s, D %u x %.1f s, DIS %u x %.1f s; Abzug auf Befehlsziel %u Ticks, Treffer %u",
                   final ? "Ende" : "Stand", b->slot, c->ord_n[1], c->ord_n[2], c->ord_n[3], c->ord_n[4], c->ord_n[0], c->ord_ticks[0], c->ord_ticks[1],
                   c->ord_ticks[2], c->ord_ticks[3], c->ord_ticks[4], c->ord_fol_n ? (double)c->ord_fol_sum / c->ord_fol_n : -1.0, c->ord_fol_n,
                   c->ord_lead_n ? (double)c->ord_lead_sum / c->ord_lead_n : -1.0, c->ord_jam * BOT_TICK_S, c->ord_close * BOT_TICK_S,
                   c->ord_pt_n[0], c->ord_pt_n[1], c->ord_pt_n[2], c->ord_pt_n[3],
                   c->ord_eff_n[1], c->ord_eff_n[1] ? c->ord_eff_sum[1] * BOT_TICK_S / c->ord_eff_n[1] : -1.0,
                   c->ord_eff_n[2], c->ord_eff_n[2] ? c->ord_eff_sum[2] * BOT_TICK_S / c->ord_eff_n[2] : -1.0,
                   c->ord_eff_n[3], c->ord_eff_n[3] ? c->ord_eff_sum[3] * BOT_TICK_S / c->ord_eff_n[3] : -1.0,
                   c->ord_eff_n[4], c->ord_eff_n[4] ? c->ord_eff_sum[4] * BOT_TICK_S / c->ord_eff_n[4] : -1.0, c->ord_tgt_fire, q->ord_hits);
        {
            char cl[160];
            int o = 0, z;
            for (z = 1; z < BOT_WC_COUNT && o < 150; z++)
                if (q->cls_shots[z] || q->cls_hits[z]) o += _snprintf_s(cl + o, sizeof cl - (size_t)o, _TRUNCATE, " c%d=%u/%u", z, q->cls_shots[z], q->cls_hits[z]);
            cl[o > 0 ? o : 0] = 0;
            if (o > 0) HLOG_I("LOCBOT: Klassen B%d%s", b->slot, cl);
        }
        { /* W810: Waffe x Entfernung - je Klasse und Band Ticks mit Ziel in Sicht/Schuesse/Treffer/Schaden (Baender lb_wd_band) */
            int z, g;
            for (z = 1; z < BOT_WC_COUNT; z++) {
                char ln[400];
                int o = 0;
                u32 any = 0;
                for (g = 0; g < LB_WD_N; g++) any |= q->wd_t[z][g] | q->wd_s[z][g] | q->wd_h[z][g];
                if (!any) continue;
                for (g = 0; g < LB_WD_N && o < 380; g++)
                    o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %u/%u/%u/%u", q->wd_t[z][g], q->wd_s[z][g], q->wd_h[z][g], q->wd_d[z][g]);
                HLOG_I("LOCBOT: Waffendistanz B%d c%d (<150/<300/<450/<600/<800/<1000/<1300/sonst: Ticks Ziel sichtbar/Schuss/Treffer/Schaden)%s", b->slot, z, ln);
            }
            {
                char ln[600];
                int o = 0;
                for (z = 0; z < LB_WD_N && o < 560; z++) {
                    o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " |");
                    for (g = 0; g < LB_WD_N && o < 580; g++) o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %u", q->wg_t[z][g]);
                }
                HLOG_I("LOCBOT: Wunschdistanz B%d (Angriff/Flanke, Ziel sichtbar: je Abstand Zeile x gewaehlte Gefechtsdistanz Spalte, Baender wie Waffendistanz)%s", b->slot, ln);
                o = 0;
                for (z = 0; z < LB_WD_N && o < 560; z++)
                    o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %u/%.1f/%.1f/%u", q->wa_n[z], q->wa_n[z] ? q->wa_v[z] / q->wa_n[z] : 0.0,
                                     q->wa_n[z] ? q->wa_tv[z] / q->wa_n[z] : 0.0, q->wa_slow[z]);
                HLOG_I("LOCBOT: Annaeherung B%d (Gefechtsdistanz >= 100 m naeher, je Band: Ticks/mein Tempo zum Ziel/sein Tempo von mir weg m/s/langsam < 3 m/s)%s", b->slot, ln);
            }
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
        /* W815: Waffenwahl nach Messtabelle (bot_wsel.c, LOC_BOT_AI §43) - Kontakt-Takte, wirksamere Waffe zurueckgehalten / aktive ausserhalb des Bands je
         * Haupt/Neben, Schuesse mit Tabellenwert / ohne Chance / davon frei / Patronen / Zyklus-Ticks, Schuesse je Band, Feuer gehalten / frei / Freigaben,
         * Chaff wahrgenommen, Lenkwaffe abgewertet */
        HLOG_I("LOCBOT: Waffenwahl B%d takte=%u besser=%u/%u ausser=%u/%u schuss=%u ohne=%u frei=%u patronen=%u zyklus=%u band=%u/%u/%u/%u/%u/%u/%u/%u "
               "halten=%u/%u/%u chaff=%u gm=%u u=%.2f", b->slot, c->ws_n, c->ws_better[0], c->ws_better[1], c->ws_out[0], c->ws_out[1], c->ws_shots,
               c->ws_low, c->ws_low_free, c->ws_low_rounds, c->ws_low_ticks, c->ws_band[0], c->ws_band[1], c->ws_band[2], c->ws_band[3], c->ws_band[4],
               c->ws_band[5], c->ws_band[6], c->ws_band[7], c->ws_hold, c->ws_hold_free, c->ws_hold_rel, c->ws_chaff, c->ws_gm_low,
               (b->st.prof.feat & BOT_F_WSEL) ? b->st.prof.w_wsel : 0.0);
        /* ---- W921 DIAG (LOC_BOT_AI §53): Kontakt-Ticks je Feuerlage (Abzug bzw. Haltegrund BOT_HOLD_x / BOT_FS_x, Reihenfolge der Aufzaehlung), ohne Lock / gelockt ---- */
        {
            const uint32_t *k0 = bot_w921_khold(b->slot, 0), *k1 = bot_w921_khold(b->slot, 1);
            /* evtab= (historischer Name, Auswertungen lesen ihn) = Abfragen mit wirksamem W921-Baustein (bot_w921_used: GMCH/EVNG) */
            if (k0 && k1)
                HLOG_I("LOCBOT-W921: Kontakt B%d s%d evtab=%u frei=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u lock=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u", b->slot,
                       b->st.side, (unsigned)bot_w921_used(b->slot),
                       k0[0], k0[1], k0[2], k0[3], k0[4], k0[5], k0[6], k0[7], k0[8], k0[9], k0[10], k0[11], k0[12], k0[13], k0[14], k0[15], k0[16],
                       k1[0], k1[1], k1[2], k1[3], k1[4], k1[5], k1[6], k1[7], k1[8], k1[9], k1[10], k1[11], k1[12], k1[13], k1[14], k1[15], k1[16]);
        }
        /* W690: Ausweichen mit/ohne Bedrohung, Seitenwahl, Kontakt-Zeit, Befreiung, Schwaechen-Zielwahl */
        HLOG_I("LOCBOT: Ass B%d dodge=%u bedroht=%u blind=%u seite=%u blockiert=%u kontakt=%u befreien=%u schwaeche=%u parkwarte=%u parkraus=%u lenk=%u tempo=%u dodgeok=%u gespart=%u bedr_en=%u/%u halten=%u", b->slot,
               c->evades, c->dodges_proj, c->dodges_blind, c->dodge_swap, c->dodge_blocked, c->contact, c->stuck_ticks, c->weak_pick,
               c->park_wait, c->park_out, c->dodge_steer, c->dodge_speed, c->dodge_ok, c->dodge_saved, c->thr_en, c->thr_n, c->dodge_hold);
        /* W735: anfliegende Geschosse je Klasse (im Hauptmonitor / nur Warnung / unbemerkt): Geschosse/ausgewichen/getroffen/getroffen trotz Ausweichen */
        HLOG_I("LOCBOT: Wahrnehmung B%d sicht=%u/%u/%u/%u warnung=%u/%u/%u/%u blind=%u/%u/%u/%u vorbei=%u/%u hinten=%u/%u/%u aufm=%u/%u", b->slot, c->pv_thr[0], c->pv_dodge[0],
               c->pv_hit[0], c->pv_hitd[0], c->pv_thr[1], c->pv_dodge[1], c->pv_hit[1], c->pv_hitd[1], c->pv_thr[2], c->pv_dodge[2], c->pv_hit[2],
               c->pv_hitd[2], c->pv_skip, c->pv_skiphit, c->pv_back[0], c->pv_back[1], c->pv_back[2], c->aw_on, c->aw_ticks);
        /* W696: Kampf-Grundgeruest - Erstkontakt (Summe Ticks ab Loslaufen / Leben mit Kontakt), Lebens-Ticks danach, Drehen im Stand, Pendeln */
        HLOG_I("LOCBOT: Kern B%d erst=%u/%u nachk=%u kontakt=%u dreh=%u pendel=%u weave=%u arm=%u/%u front=%u armwhy=%u/%u/%u/%u rueckw=%u", b->slot,
               c->first_sum, c->first_n, c->post_contact, c->contact, c->spin, c->goal_osc, c->weave, c->arm_on, c->arm_n, c->front_ticks,
               c->arm_why[0], c->arm_why[1], c->arm_why[2], c->arm_why[3], c->face_rev); /* W719: rueckw = Ausrichtung im Kontakt */
        /* W723: Stellung - Taktik-Takte im Gefecht / Summe der Gegner mit Sicht auf mich, gewaehlte Stellung vor einem weiteren Gegner verdeckt,
         * Rueckzug-Takte in Deckung / ins Freie, Ausloeser Ueberzahl / Munition, Kreisen zur Flanke */
        HLOG_I("LOCBOT: Stellung B%d takte=%u sichtbar=%u verdeckt=%u rueckzug=%u/%u ueberzahl=%u muni=%u flanke=%u",
               b->slot, c->pos_n, c->pos_seen, c->pos_hid, c->ret_cover, c->ret_open, c->ret_outnum, c->ret_ammo, c->weave_flank);
        /* W807 Stellung im Gefecht (LOC_BOT_AI §38, Wahrheit, je Taktik-Takt): Takte / Summe Gegner mit Sicht auf mich in Reichweite / offen vor >= 2 /
         * >= 2 in Reichweite / davon Deckung gegen den zweiten / Hoehe ueber dem Ziel (Summe m, Takte >= 5 m) / Weg m / Stellungswechsel (gesamt/neues Ziel/neue Absicht) / Summe Abstand m /
         * Flanke Takte/gebunden / Entfernung besser naeher/weiter/hier */
        if (b->st.measure) /* W813: nur mit Labor-Messung */
            HLOG_I("LOCBOT: Position B%d takte=%u sicht=%u offen2=%u zwei=%u deck2=%u hoehe=%d/%u weg=%u wechsel=%u/%u/%u abst=%u flanke=%u/%u entf=%u/%u/%u ursache=%u/%u/%u/%u/%u/%u halt=%u/%u/%u/%u/%u seitl=%u kipp=%u/%u/%u/%u/%u/%u an=%u",
               b->slot, c->pq_n, c->pq_seen, c->pq_open2, c->pq_two, c->pq_cov2, (int)c->pq_dh, c->pq_hi, c->pq_mv, c->pq_shift, c->pq_sh_tgt, c->pq_sh_int, c->pq_dist,
               c->pq_flank, c->pq_flankb, c->pq_rng[0], c->pq_rng[1], c->pq_rng[2], c->pq_sc[0], c->pq_sc[1], c->pq_sc[2], c->pq_sc[3],
               c->pq_sc[4], c->pq_sc[5], c->pq_hm[0], c->pq_hm[1], c->pq_hm[2], c->pq_hm[3], c->pq_hm[4], c->pq_lat, c->pq_hd[0], c->pq_hd[1], c->pq_hd[2], c->pq_hd[3], c->pq_hd[4],
               c->pq_hd[5], c->pq_at); /* W809: Wechsel aus der Stellungswahl
               * (Mechanismus / Abstand der bisherigen Stellung, bot_api.h pq_sc/pq_hm), Takte am Stellungsziel */
        /* W804 Lage (LOC_BOT_AI §35): Zielwahl gegen die Wahrheit - Gefechts-Takte, Lock auf mich (Takte/Ziel = Locker), >= 2 in Reichweite
         * (Takte/Ziel = wenigste LP, Takte/Ziel = groesste Bedrohung), Kreuzfeuer-Takte; Rueckzuege/tot binnen 20 s/unnoetig; Tode/ohne Rueckzug bei
         * >= 2 Gegnern auf mir; Verhalten: Lage-Rueckzug, LP-Rueckzug gehalten, Wertwahl, Takte mit Bedrohungsbild */
        HLOG_I("LOCBOT: Lagebild B%d takte=%u lock=%u/%u wenig=%u/%u bedr=%u/%u kreuz=%u rueckzug=%u/%u/%u tode=%u/%u lage=%u halten=%u wert=%u bild=%u lp=%.0f",
               b->slot, c->tw_n, c->tw_lock[0], c->tw_lock[1], c->tw_low[0], c->tw_low[1], c->tw_thr[0], c->tw_thr[1], c->cf_ticks, c->ret_n,
               c->ret_die, c->ret_unn, c->die_n, c->die_late, c->sit_lost, c->sit_hold, c->sit_pick, c->sit_n, b->st.aw_hp); /* lp = eigene LP im letzten KI-Tick */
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
            /* W732: Ausruecken/Marsch bis zum ersten Kontakt je Leben (Zaehler aus dem Bot-Zustand): Luecken zwischen Leben (Wrack/STANDBY),
             * Marsch-Ticks, Ticks je Gang R/1-5/Stand, Grund unter dem 5. Gang (BOT_GW_*), Grund fuer gedrosseltes Tempo (BOT_NW_*), langsam
             * (< 3 m/s), Befreiung, Tempo-Summe x 10, Weg/Luftlinie bis Kontakt, Gang 4 trotz Vollgas-Wunsch auf offener Strecke, Absicht */
            HLOG_I("LOCBOT: Marsch B%d tot=%u/%u ticks=%u gang=%u/%u/%u/%u/%u/%u/%u gw=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u "
                   "nw=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u langsam=%u befrei=%u v10=%u weg=%u/%u/%u g4voll=%u schnitt=%u abs=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u "
                   "aus=%u/%u ausnw=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u",
                   b->slot, c->mar_dead_sum, c->mar_dead_n, c->mar_ticks, c->mar_gear[0], c->mar_gear[1], c->mar_gear[2], c->mar_gear[3],
                   c->mar_gear[4], c->mar_gear[5], c->mar_gear[6], c->mar_gwhy[0], c->mar_gwhy[1], c->mar_gwhy[2], c->mar_gwhy[3],
                   c->mar_gwhy[4], c->mar_gwhy[5], c->mar_gwhy[6], c->mar_gwhy[7], c->mar_gwhy[8], c->mar_gwhy[9], c->mar_gwhy[10],
                   c->mar_nwhy[0], c->mar_nwhy[1], c->mar_nwhy[2], c->mar_nwhy[3], c->mar_nwhy[4], c->mar_nwhy[5], c->mar_nwhy[6],
                   c->mar_nwhy[7], c->mar_nwhy[8], c->mar_nwhy[9], c->mar_nwhy[10], c->mar_nwhy[11], c->mar_slow, c->mar_unstuck,
                   c->mar_v10, c->mar_cpath, c->mar_cline, c->mar_cn, c->mar_lowg, c->path_cut, c->mar_int[0], c->mar_int[1], c->mar_int[2],
                   c->mar_int[3], c->mar_int[4], c->mar_int[5], c->mar_int[6], c->mar_int[7], c->mar_int[8], c->mar_int[9], c->mar_int[10],
                   c->mar_xticks, c->mar_xstand, c->mar_xnw[0], c->mar_xnw[1], c->mar_xnw[2], c->mar_xnw[3], c->mar_xnw[4], c->mar_xnw[5],
                   c->mar_xnw[6], c->mar_xnw[7], c->mar_xnw[8], c->mar_xnw[9], c->mar_xnw[10], c->mar_xnw[11]);
            /* W806: Tempo im Gefecht (Ticks, Gang R/1-5/Stand, Tempo-Summe x 10, unter 3 m/s; je Bewegungsart BOT_MV_* Ticks/Tempo-Summe/Stand+1.-2. Gang)
             * und Wende nach dem Loslaufen je Phase (0 erstes Leben, 1 Neustart: Leben/Kursfehler x 100/Ticks bis Kurs/Drehen im Stand/Ticks bis 200 m/Anzahl) */
            HLOG_I("LOCBOT: Tempo B%d kampf=%u gang=%u/%u/%u/%u/%u/%u/%u v10=%u langsam=%u mvt=%u/%u/%u/%u/%u/%u mvv=%u/%u/%u/%u/%u/%u "
                   "mvl=%u/%u/%u/%u/%u/%u rs0=%u/%u/%u/%u/%u/%u rs1=%u/%u/%u/%u/%u/%u mo=%u mnw=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u "
                   "mgw=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u mdreh=%u",
                   b->slot, c->cb_ticks, c->cb_gear[0], c->cb_gear[1], c->cb_gear[2], c->cb_gear[3], c->cb_gear[4], c->cb_gear[5], c->cb_gear[6],
                   c->cb_v10, c->cb_slow, c->cb_mv[0], c->cb_mv[1], c->cb_mv[2], c->cb_mv[3], c->cb_mv[4], c->cb_mv[5], c->cb_mv_v10[0],
                   c->cb_mv_v10[1], c->cb_mv_v10[2], c->cb_mv_v10[3], c->cb_mv_v10[4], c->cb_mv_v10[5], c->cb_mv_low[0], c->cb_mv_low[1],
                   c->cb_mv_low[2], c->cb_mv_low[3], c->cb_mv_low[4], c->cb_mv_low[5], c->rs_n[0], c->rs_e100[0], c->rs_turn[0], c->rs_spin[0],
                   c->rs_x[0], c->rs_xn[0], c->rs_n[1], c->rs_e100[1], c->rs_turn[1], c->rs_spin[1], c->rs_x[1], c->rs_xn[1], c->cb_mo, c->cb_nw[0], c->cb_nw[1], c->cb_nw[2], c->cb_nw[3], c->cb_nw[4], c->cb_nw[5], c->cb_nw[6],
                   c->cb_nw[7], c->cb_nw[8], c->cb_nw[9], c->cb_nw[10], c->cb_nw[11], c->cb_gw[0], c->cb_gw[1], c->cb_gw[2], c->cb_gw[3], c->cb_gw[4],
                   c->cb_gw[5], c->cb_gw[6], c->cb_gw[7], c->cb_gw[8], c->cb_gw[9], c->cb_gw[10], c->cb_turn);
            { /* W814: Anfahrt je Phase U (noch kein Ziel) / K (Ziel bekannt, noch kein Kontakt): Ticks, Gang R/1-5/Stand, Tempo x 10, Grund unter dem
               * 5. Gang (BOT_GW_*), gedrosselt je Navigationsgrund (BOT_NW_*); U: Zusammenhalt, Absicht; K: Leben/Zielabstand/Ticks bis zum Ziel;
               * Verbuendete in 400 m beim ersten Kontakt (Summe/allein) */
                char au[400], ak[400];
                int ou = 0, ok = 0, z;
                for (z = 0; z < 7; z++) {
                    ou += _snprintf_s(au + ou, sizeof au - (size_t)ou, _TRUNCATE, "%s%u", z ? "/" : " ug=", c->ap_u_gear[z]);
                    ok += _snprintf_s(ak + ok, sizeof ak - (size_t)ok, _TRUNCATE, "%s%u", z ? "/" : " kg=", c->ap_k_gear[z]);
                }
                for (z = 0; z < BOT_GW_N; z++) {
                    ou += _snprintf_s(au + ou, sizeof au - (size_t)ou, _TRUNCATE, "%s%u", z ? "/" : " ugw=", c->ap_u_gw[z]);
                    ok += _snprintf_s(ak + ok, sizeof ak - (size_t)ok, _TRUNCATE, "%s%u", z ? "/" : " kgw=", c->ap_k_gw[z]);
                }
                for (z = 0; z < BOT_NW_N; z++) {
                    ou += _snprintf_s(au + ou, sizeof au - (size_t)ou, _TRUNCATE, "%s%u", z ? "/" : " unw=", c->ap_u_nw[z]);
                    ok += _snprintf_s(ak + ok, sizeof ak - (size_t)ok, _TRUNCATE, "%s%u", z ? "/" : " knw=", c->ap_k_nw[z]);
                }
                for (z = 0; z < BOT_INT_COUNT; z++)
                    ou += _snprintf_s(au + ou, sizeof au - (size_t)ou, _TRUNCATE, "%s%u", z ? "/" : " uabs=", c->ap_u_int[z]);
                HLOG_I("LOCBOT: Anfahrt B%d u=%u uv10=%u uleash=%u%s k=%u kv10=%u kn=%u kd=%u kt=%u%s kontakt_vb=%u/%u erst0=%u/%u zug=%u/%u bogen=%u/%u", b->slot, c->ap_u_ticks,
                       c->ap_u_v10, c->ap_u_leash, au, c->ap_k_ticks, c->ap_k_v10, c->ap_k_n, c->ap_k_dsum, c->ap_k_tsum, ak, c->ap_c_ally, c->ap_c_alone,
                       c->ap_c0_sum, c->ap_c0_n, c->ap_pull_n, c->ap_pull_back, c->ap_arc_n, c->ap_arc_keep); /* W814 zug = Zugpruefungen/zurueckgenommen, bogen = Bremsfaelle 0,3-0,6 rad/
                                                                                     * davon Bogen mit Tempo */
            }
            HLOG_I("LOCBOT: Chaff B%d gedrueckt=%u lenkwaffe=%u alarm=%u ungelenkt_unterlassen=%u", b->slot, c->chaff, c->chaff_proj,
                   c->chaff_alarm, c->chaff_unguided);
            HLOG_I("LOCBOT: Lenkwaffe B%d gehalten_chaff=%u gehalten_lenkung=%u gehalten_kuppe=%u", b->slot, c->gm_chaff, c->gm_track,
                   c->gm_los); /* W733 (Ticks) */
            HLOG_I("LOCBOT: Kampfentfernung B%d takte=%u wunsch=%.0f naeher=%u weiter=%u lenk_chaff=%u", b->slot, c->rg_n, c->rg_n ? (double)c->rg_sum / c->rg_n : 0.0,
                   c->rg_in, c->rg_out, c->rg_gm); /* W810: Stellungswahl mit Wunschentfernung (Takte, Mittel m, >= 100 m naeher/weiter als jetzt), Lenkwaffe gegen Chaff */
            HLOG_I("LOCBOT: Flaeche B%d ziel_flaeche=%u", b->slot, c->ar_pick); /* W800: Zielwechsel durch weitere Gegner in der Flaeche */
            HLOG_I("LOCBOT: Hang B%d gehalten_rohr=%u gehalten_muendung=%u rekrut_kante=%u", b->slot, c->sl_brl, c->sl_los, c->sl_rk); /* W801 (Ticks) */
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
    if (g_cfg.loc_bots_diag && s_lb.squad.n_cmd) /* DIAG W731 (nur Labor) */
        HLOG_I("LOCBOT-COMM: %s Befehle %u, Ereignisse copy %u full %u none %u help %u lost %u rel %u arr %u", final ? "Ende" : "Stand",
               s_lb.squad.n_cmd, s_lb.squad.n_ev_kind[BOT_EV_COPY], s_lb.squad.n_ev_kind[BOT_EV_ALL_ASSIGNED], s_lb.squad.n_ev_kind[BOT_EV_NO_UNITS],
               s_lb.squad.n_ev_kind[BOT_EV_HELP], s_lb.squad.n_ev_kind[BOT_EV_LOST], s_lb.squad.n_ev_kind[BOT_EV_RELEASED],
               s_lb.squad.n_ev_kind[BOT_EV_ARRIVED]);
    if (s_lb.nf_n[LBN_REPLY] | s_lb.nf_n[LBN_CALL] | s_lb.nf_n[LBN_TEAM] | s_lb.nf_enemy | s_lb.nf_replay) /* W802 */
        HLOG_I("LOCBOT-NOTIFY: %s eigen=%u ruf=%u team=%u gegner_ausgeblendet=%u wiedergabe_ausgeblendet=%u", final ? "Ende" : "Stand",
               s_lb.nf_n[LBN_REPLY], s_lb.nf_n[LBN_CALL], s_lb.nf_n[LBN_TEAM], s_lb.nf_enemy, s_lb.nf_replay);
    if (s_lb.mode == 0 && s_lb.cq_have) { /* W890: Conquest-Basen (nur Zaehler) */
        int j, n0 = 0, n1 = 0, nn = 0;
        for (j = 0; j < (int)rd32(LB_NBASE) && j < BOT_MAX_BASES; j++) { if (s_lb.cq_own[j] == 0) n0++; else if (s_lb.cq_own[j] == 1) n1++; else nn++; }
        HLOG_I("LOCBOT-CQ: %s Abbrueche S0=%u/%u/%u S1=%u/%u/%u (umkaempft/zerstoert/verlassen) Fortschritt_s S0=%.1f S1=%.1f", final ? "Ende" : "Stand",
               s_lb.cq_abort[0][0], s_lb.cq_abort[0][1], s_lb.cq_abort[0][2], s_lb.cq_abort[1][0], s_lb.cq_abort[1][1], s_lb.cq_abort[1][2],
               s_lb.cq_prog_t[0] * BOT_TICK_S, s_lb.cq_prog_t[1] * BOT_TICK_S);
        HLOG_I("LOCBOT-CQ: %s Einnahmen S0=%u S1=%u neutral_geworden=%u Besitz S0=%d S1=%d neutral=%d Wert_ein S0=%u/%u S1=%u/%u Kasse %d/%d Tick %u",
               final ? "Ende" : "Stand", s_lb.cq_take[0], s_lb.cq_take[1], s_lb.cq_lost, n0, n1, nn, s_lb.cq_wtake[0], s_lb.cq_wsum[0], s_lb.cq_wtake[1],
               s_lb.cq_wsum[1], (int)rd32(LB_SIDEPTS), (int)rd32(LB_SIDEPTS + 4u), rd32(LB_TICK));
        if (g_cfg.loc_bots_diag) { /* DIAG W893: je Basis Besitzer/Kassen-Seite/hoechster Fortschritt Seite 0/1 (nur Zahlen) */
            char ln[400];
            int o = 0, p;
            for (j = 0; j < (int)rd32(LB_NBASE) && j < BOT_MAX_BASES && o < 360; j++) {
                u32 rec = LB_BASE0 + (u32)j * 0x4Cu;
                int pm[2] = { 0, 0 };
                for (p = 0; p < 10; p++) {
                    int pr = (int)rd32(rec + 0x0Cu + 4u * (u32)p), sd = (int)(rd16(lb_vt(p) + 0x8Cu) & 1u);
                    if ((rd32(LB_MASK) >> p & 1u) && pr > pm[sd]) pm[sd] = pr;
                }
                o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " b%d=%d/%d/%d/%d", j, (int)rd32(rec), (int)rd32(rec + 0x04u), pm[0], pm[1]);
            }
            ln[o < 0 ? 0 : o] = 0;
            HLOG_I("LOCBOT-CQB: Tick %u%s", rd32(LB_TICK), ln);
        }
    }
    if (s_lb.mode == 2) { /* W890: CTC je Container (Index = Seite des Containers; nur Zaehler) */
        int k;
        for (k = 0; k < 2; k++)
            if (s_lb.ctc[k].have)
                HLOG_I("LOCBOT-CTC: %s Container %d aufnahmen_eigen=%u aufnahmen_gegner=%u getragen_eigen_s=%.1f getragen_gegner_s=%.1f gewertet=%u "
                       "fallen=%u traeger_abgeschossen=%u heimgekehrt=%u liegt_draussen_s=%.1f bestand=%d", final ? "Ende" : "Stand", k,
                       s_lb.ctc[k].pick[0], s_lb.ctc[k].pick[1], s_lb.ctc[k].carry[0] * BOT_TICK_S, s_lb.ctc[k].carry[1] * BOT_TICK_S,
                       s_lb.ctc[k].cap, s_lb.ctc[k].drop, s_lb.ctc[k].kill, s_lb.ctc[k].ret, s_lb.ctc[k].away_t * BOT_TICK_S, s_lb.ctc[k].stock);
    }
    InterlockedExchange(&s_hud_p95, (LONG)p95);
    InterlockedExchange(&s_hud_stuck, stuck);
}

/* Rufname ohne "[BOT] "/"BOT-" */
static void lb_callsign(int slot, wchar_t *out, int cap)
{
    const lb_bot_t *b = lb_find(slot);
    const char *n = b ? b->name : "";
    if (strncmp(n, "[BOT] ", 6) == 0) n += 6;
    else if (strncmp(n, "BOT-", 4) == 0) n += 4;
    if (!n[0] || MultiByteToWideChar(CP_UTF8, 0, n, -1, out, cap) <= 0) _snwprintf_s(out, (size_t)cap, _TRUNCATE, L"B%d", slot + 1);
}

/* W802: Platzhalter eines Textes aus der lang-Datei genau wie erwartet ("s", "d", "ss"; "%%" zaehlt nicht) - sonst ohne Platzhalter zeigen */
static int lb_fmt_ok(const wchar_t *f, const char *want)
{
    for (; *f; f++) {
        if (*f != L'%') continue;
        if (f[1] == L'%') { f++; continue; }
        if (!*want || (wchar_t)*want != f[1]) return 0;
        want++;
        f++;
    }
    return *want == 0;
}

/* W802: Pilotname eines Platzes aus der Spielerliste des Spiels (was das Spiel ohnehin zeigt; nur druckbares ASCII, sonst "P<n>") */
static void lb_pilot_name(int slot, wchar_t *out, int cap)
{
    char raw[LB_PILOT_NAME_LEN + 1], nm[LCH_NAME_MAX + 1];
    u32 P = rd32(LB_PEERS);
    raw[0] = 0;
    __try {
        if (P && slot >= 0 && slot < 10) memcpy(raw, (const void *)(uintptr_t)(P + 0x4Cu + (u32)slot * 0x300u + LB_PILOT_NAME), LB_PILOT_NAME_LEN);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        raw[0] = 0;
    }
    raw[LB_PILOT_NAME_LEN] = 0;
    lch_name_clean(raw, nm, (int)sizeof nm);
    if (!raw[0] || strcmp(nm, "?") == 0 || MultiByteToWideChar(CP_UTF8, 0, nm, -1, out, cap) <= 0)
        _snwprintf_s(out, (size_t)cap, _TRUNCATE, L"P%d", slot + 1);
}

/* W802: Text einer Meldung (lbn_plan) aus der lang-Datei. Rueckmeldungen der Bots EN wie W731 (Funk), Team-Info je Sprache. 0 = nichts */
static int lb_notify_text(const lbn_msg *m, wchar_t *out, int cap)
{
    wchar_t fmt[96], nm[24], un[32], uf[32];
    if (!m->lang) return 0;
    sb_lang_w(m->lang, fmt, 96);
    if (m->arg == LBN_ARG_BOT && lb_fmt_ok(fmt, "s")) {
        lb_callsign(m->bot, nm, 24);
        _snwprintf_s(out, (size_t)cap, _TRUNCATE, fmt, nm);
    } else if (m->arg == LBN_ARG_N && lb_fmt_ok(fmt, "d")) {
        _snwprintf_s(out, (size_t)cap, _TRUNCATE, fmt, m->n);
    } else if (m->arg == LBN_ARG_PILOT && lb_fmt_ok(fmt, "ss")) {
        lb_pilot_name(m->leader, nm, 24);
        sb_lang_w(m->n == 1 ? "loc.botcomm.unit1" : "loc.botcomm.units", uf, 32);
        if (lb_fmt_ok(uf, "d")) _snwprintf_s(un, 32, _TRUNCATE, uf, m->n);
        else wcsncpy_s(un, 32, uf, _TRUNCATE);
        _snwprintf_s(out, (size_t)cap, _TRUNCATE, fmt, nm, un);
    } else if (!wcschr(fmt, L'%')) wcsncpy_s(out, (size_t)cap, fmt, _TRUNCATE);
    else return 0;
    return out[0] != 0;
}

/* W802: Wiedergabe (Replay-Viewer bzw. Titel-Demo, Spielmodus [0x306B30] == 2, loc_replayctl.h) - dort nie Bot-Meldungen */
#define LB_RPMODE 0x306B30u

/* Ereignisse eines Befehls-Ticks: Funk-Schnittstelle (F2) und Benachrichtigungen (W802, nur lokal, je Tick einmal). Jeder Client
 * entscheidet aus dem deterministischen Ereignis und seinem eigenen Platz/Team (lbn_plan); nichts geht zurueck in die Simulation. */
static void lb_comm_say(u32 k)
{
    int me = (int)rd32(LB_ME), e, i, nm;
    lbn_in in;
    lbn_msg m[LBN_MAX];
    lbn_stat st = { 0, 0 };
    if ((int64_t)k <= s_lb.comm_shown) return; /* Wiederholung desselben Ticks: nicht doppelt */
    s_lb.comm_shown = (int64_t)k;
    for (e = 0; e < s_lb.squad.n_ev; e++) {
        const bot_comm_ev *ev = &s_lb.squad.ev[e];
        if (g_cfg.loc_bots_diag) /* DIAG (nur Labor): Ereignis als Zahlen */
            HLOG_I("LOCBOT-COMM k=%u ev=%d fuehrer=%d bot=%d befehl=%d ziel=%d n=%d", k, ev->kind, ev->leader, ev->bot, ev->ord,
                   ev->bot >= 0 && lb_find(ev->bot) ? lb_find(ev->bot)->st.ord_tgt : -1, ev->n);
        if (s_radio) s_radio(ev->kind, ev->leader, ev->bot, ev->ord, ev->leader == me); /* F2 (SB-Funkstimmen): Anschluss hier */
    }
    memset(&in, 0, sizeof in);
    in.ev = s_lb.squad.ev;
    in.n_ev = s_lb.squad.n_ev;
    in.me = me;
    in.replay = rd32(LB_RPMODE) == 2u;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const lb_bot_t *b = lb_find(i);
        /* VT-Team wie lb_world/loc_commteam (VT+0x8C), nur Plaetze im Match; Battle Royal: keine Seite */
        in.side[i] = s_lb.mode == 1 || !(rd32(LB_MASK) >> i & 1u) ? -1 : (int)(rd16(lb_vt(i) + 0x8Cu) & 1u);
        in.no_tgt[i] = (unsigned char)(b && b->st.ord_tgt < 0);
    }
    nm = lbn_plan(&in, m, LBN_MAX, &st);
    s_lb.nf_enemy += st.enemy;
    s_lb.nf_replay += st.replay;
    for (i = 0; i < nm; i++) {
        wchar_t t[128];
        if (!lb_notify_text(&m[i], t, 128)) continue;
        notify_post(NF_INFO, m[i].key, t, NULL, LBN_TTL_MS, 0);
        s_lb.nf_n[m[i].kind & 3]++;
        /* Beleg ohne Texte/Namen: Art, Schluessel (Plaetze), Befehl, Zahl */
        HLOG_I("LOCBOT-NOTIFY k=%u %s key=%s befehl=%d n=%d", k, lbn_kind_name(m[i].kind), m[i].key, m[i].ord, m[i].n);
    }
}

/* Befehls-Tick: Eingang = Saetze des zuletzt verrechneten Ticks (Satzpuffer), Lock je Platz, Weltbild; Menschen = Maske ohne Bot-Plaetze.
 * Genau einmal je Entnahme-Index (bot_squad_tick prueft den Tick); vor dem ersten bot_think des Ticks. */
static void lb_comm_tick(u32 k)
{
    bot_squad_in in;
    bot_state *bp[LB_MAXB];
    u32 mask, cur, j;
    int n = 0, i, first = -1;
    uint16_t bots = 0;
    if ((int64_t)k <= s_lb.squad.tick) return;
    for (i = 0; i < s_lb.n; i++) {
        lb_bot_t *b = &s_lb.b[i];
        bots |= (uint16_t)(1u << b->slot);
        if (!b->inited) continue;
        bp[n++] = &b->st;
        if (first < 0) first = i;
    }
    if (first < 0) return;
    memset(&in, 0, sizeof in);
    mask = rd32(LB_MASK) & 0x3FFu;
    cur = rd32(LB_CMDCUR) & 1u;
    for (j = 0; j < 10u; j++) {
        unsigned lt = rd16(lb_vt((int)j) + 0x37Au);
        memcpy(in.cmd[j].b, (const void *)(uintptr_t)(LB_CMDBUF + (cur * 10u + j) * 14u), 14);
        in.lock[j] = (mask >> j & 1u) && lt < 10u ? (int)lt : -1;
    }
    in.humans = (uint16_t)(mask & ~(u32)bots);
    lb_world(&s_lb.b[first], &s_world); /* vt[] und Basen (gleich fuer alle Bots) */
    bot_squad_tick(&s_lb.squad, bp, n, &s_world, &s_map, &in, (int64_t)k);
    if (s_lb.squad.n_ev) lb_comm_say(k);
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
        if (g_cfg.loc_test_mission_s > 0 && !s_lb.test_left_set) {
            /* TEST (W958, nur Beleglaeufe, alle Clients mit derselben Einstellung): Restzeit der Mission einmal auf
             * loc_test_mission_s kuerzen (20 Ticks/s, [0x30700C]) - Zeitende (Code 6) statt 60 min. Schreibt im Entnahmeweg
             * des Lockstep-Rahmens k, also auf jedem Client an derselben Stelle. */
            u32 want = (u32)g_cfg.loc_test_mission_s * 20u, left = rd32(LB_LEFT);
            if (left > want) {
                *(volatile u32 *)(uintptr_t)LB_LEFT = want;
                HLOG_W("LOCBOT: TEST loc_test_mission_s - Restzeit %u -> %u Ticks (Rahmen %u)", left, want, k);
            }
            if (left) s_lb.test_left_set = 1; /* Uhr laeuft (vorher 0 = noch nicht gesetzt) */
        }
        lb_track(tick);
        loc_gnd_tick(tick); /* W854 DIAG/TEST (loc_gnd_diag, loc_gnd_test), Standard aus */
        if (s_lb.map_ok) lb_comm_tick(k); /* W731: Befehle der Menschen (einmal je Tick, vor dem ersten bot_think) */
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
                lb_manip_diag(b, &cmd, k); /* DIAG W890 */
                QueryPerformanceCounter(&t1);
                if (lb_nolock(b)) bot_cmd_set_button(&cmd, BOT_BTN_LOCK, 0); /* TEST W735: Seite ohne Lock */
                memcpy(f->in, cmd.b, 14);
                if (g_cfg.loc_bots_projdiag == 2) { /* DIAG W803: aktive Nebenwaffe ist eine Nahkampfwaffe (alle 20 Ticks und bei jedem Abzug) */
                    const bot_own *ow = &s_world.own;
                    int a = ow->active_sub, w = a >= 3 && a < BOT_WSLOTS ? (int)ow->slot[a].weapon : -1, fs = bot_cmd_button(&cmd, BOT_BTN_FIRE_SUB);
                    if (w >= 0 && w < s_map.n_weapons && s_map.wcaps[w].melee && (fs || (k % 20u) == 0u) && s_shot_log++ < 40000u)
                        HLOG_I("LOCBOT-MELEE B%d k=%u t=%u act_sub=%d w=%d abzug=%d mag=%d want_sub=%d tgt=%d d=%.0f en=%.2f", b->slot, k, tick, a, w, fs,
                               ow->slot[a].mag, b->st.want_sub, b->st.target,
                               b->st.target >= 0 && b->st.target < BOT_MAX_VT ? sqrt((s_world.vt[b->st.target].pos.x - ow->pos.x) * (s_world.vt[b->st.target].pos.x - ow->pos.x) +
                                                                           (s_world.vt[b->st.target].pos.z - ow->pos.z) * (s_world.vt[b->st.target].pos.z - ow->pos.z)) : -1.0,
                               ow->energy_max > 0.0 ? ow->energy / ow->energy_max : -1.0);
                }
                if (g_cfg.loc_bots_projdiag == 2) { /* DIAG W805: Nahkampf-Schlag - Lage beim Abzug (Flanke, Arm/Rumpf zum Ziel, Zustand des VT) und
                                                     * Wirkung 30 Ticks spaeter (Nahkampftreffer VT+0x910 des Schlaegers, LP des Ziels; FUN_000D61F0) */
                    const bot_own *ow = &s_world.own;
                    int a = ow->active_sub, w = a >= 3 && a < BOT_WSLOTS ? (int)ow->slot[a].weapon : -1, tg = b->st.target;
                    u32 vme = lb_vt(b->slot);
                    int fs = bot_cmd_button(&cmd, BOT_BTN_FIRE_SUB), fs0 = b->ml_fs;
                    b->ml_fs = fs;
                    if (b->st.mel_phase == 1 /* BOT_MEL_GO */ && tg >= 0 && tg < BOT_MAX_VT && (k % 5u) == 0u && s_shot_log < 40000u) {
                        const bot_vt *tv = &s_world.vt[tg];
                        double dx = tv->pos.x - ow->pos.x, dz = tv->pos.z - ow->pos.z, dd = sqrt(dx * dx + dz * dz), br = atan2(dx, dz);
                        if (dd < 120.0) {
                            s_shot_log++;
                            HLOG_I("LOCBOT-MLG B%d k=%u tgt=%d d=%.1f en=%.2f arm=%.3f rumpf=%.3f flanke=%.2f tarm=%.2f sub=%d w=%d wechsel=%d v=%.1f int=%d seite=%d",
                                   b->slot, k, tg, dd, ow->energy_max > 0.0 ? ow->energy / ow->energy_max : -1.0, bot_wrap(ow->aim_yaw - br),
                                   bot_wrap(ow->hull_yaw - br), bot_wrap(atan2(-dx, -dz) - tv->hull_yaw), bot_wrap(tv->aim_yaw - atan2(-dx, -dz)), a, w,
                                   ow->switching, sqrt(ow->vel.x * ow->vel.x + ow->vel.z * ow->vel.z), b->st.intent, b->st.mel_side);
                        }
                    }
                    if (w >= 0 && w < s_map.n_weapons && s_map.wcaps[w].melee && fs && !fs0 && tg >= 0 && tg < BOT_MAX_VT && b->ml_k0 == 0u) {
                        const bot_vt *tv = &s_world.vt[tg];
                        u32 to = rd32(lb_vt(tg) + 0xCu);
                        double dx = tv->pos.x - ow->pos.x, dz = tv->pos.z - ow->pos.z, br = atan2(dx, dz);
                        b->ml_k0 = k;
                        b->ml_tgt = tg;
                        b->ml_hp0 = to ? (int)(int16_t)rd16(to) : -1;
                        b->ml_hit0 = (int)rd32(vme + 0x910u);
                        if (s_shot_log++ < 40000u)
                            HLOG_I("LOCBOT-MLS B%d k=%u t=%u w=%d tgt=%d d=%.1f arm=%.3f rumpf=%.3f flanke=%.2f tarm=%.2f en=%.2f/%.2f v=%.1f tv=%.1f st=%02X/%02X 94=%08X 9C=%08X",
                                   b->slot, k, tick, w, tg, sqrt(dx * dx + dz * dz), bot_wrap(ow->aim_yaw - br), bot_wrap(ow->hull_yaw - br),
                                   bot_wrap(atan2(-dx, -dz) - tv->hull_yaw), bot_wrap(tv->aim_yaw - atan2(-dx, -dz)), ow->energy, ow->energy_max,
                                   sqrt(ow->vel.x * ow->vel.x + ow->vel.z * ow->vel.z), sqrt(tv->vel.x * tv->vel.x + tv->vel.z * tv->vel.z),
                                   rd8(vme + 4u), rd8(vme + 5u), rd32(vme + 0x94u), rd32(vme + 0x9Cu));
                    }
                    if (b->ml_k0 && k >= b->ml_k0 + 30u) {
                        u32 to = rd32(lb_vt(b->ml_tgt) + 0xCu);
                        if (s_shot_log++ < 40000u)
                            HLOG_I("LOCBOT-MLW B%d k=%u tgt=%d treffer=%d lp=%d->%d en=%.2f", b->slot, b->ml_k0, b->ml_tgt, (int)rd32(vme + 0x910u) - b->ml_hit0,
                                   b->ml_hp0, to ? (int)(int16_t)rd16(to) : -1, ow->energy);
                        b->ml_k0 = 0u;
                    }
                }
                if (g_cfg.loc_bots_projdiag == 2 && bot_cmd_button(&cmd, BOT_BTN_FIRE_SUB)) { /* DIAG W733: Nebenabzug, wenn ein Luftzerleger im Satz ist */
                    const bot_own *ow = &s_world.own;
                    int a = ow->active_sub, w = a >= 3 && a < BOT_WSLOTS ? (int)ow->slot[a].weapon : -1, z, air = 0;
                    for (z = 3; z < BOT_WSLOTS; z++)
                        if (ow->slot[z].weapon < s_map.n_weapons && s_map.wcaps[ow->slot[z].weapon].airburst) air = 1;
                    if (air && s_shot_log++ < 40000u)
                        HLOG_I("LOCBOT-FS B%d k=%u t=%u act_sub=%d w=%d luft=%d tgt=%d d=%.0f wechsel=%d want_sub=%d sel_cool=%d", b->slot, k, tick, a, w,
                               w >= 0 && w < s_map.n_weapons ? s_map.wcaps[w].airburst : -1, b->st.target,
                               b->st.target >= 0 && b->st.target < BOT_MAX_VT ? sqrt((s_world.vt[b->st.target].pos.x - ow->pos.x) * (s_world.vt[b->st.target].pos.x - ow->pos.x) +
                                                                           (s_world.vt[b->st.target].pos.z - ow->pos.z) * (s_world.vt[b->st.target].pos.z - ow->pos.z)) : -1.0,
                               ow->switching, b->st.want_sub, b->st.sel_cool);
                }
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
                if (g_cfg.loc_bots_gearprobe == 2 && b->t_run) { /* DIAG W734 nur Solo-Labor: Anfahrprobe. Ab 300 m vom Lebensbeginn (freies
                    * Gelaende) je Versuch 6 s Stand (Leerlauf, Bremse), 20 s Vollgas geradeaus (Hebel 0) aus dem Stand, dann 10 s der Bot selbst (richtet
                    * sich neu aus). Variante reihum je Versuch und Platz: fester Gang 1-5 bzw. 6 = stufig nach Tempo (Gangspitzen gear_speed x v_max,
                    * hoch ab 0,85 x Spitze, zurueck unter 0,6 x Spitze des kleineren Gangs, 5. ab g5_up). Tempo alle 0,5 s (4-Tick-Mittel). */
                    const bot_own *ow = &s_world.own;
                    double v = ow->vavg_ok ? ow->vavg : sqrt(ow->vel.x * ow->vel.x + ow->vel.z * ow->vel.z), vm = s_map.vt[b->vt].v_max;
                    double dl = sqrt((ow->pos.x - b->st.life_pos.x) * (ow->pos.x - b->st.life_pos.x) + (ow->pos.z - b->st.life_pos.z) * (ow->pos.z - b->st.life_pos.z));
                    if (!ow->cockpit.running) b->ap_on = 0;
                    else if (!b->ap_on && dl >= 300.0) { b->ap_on = 1; b->ap_k0 = k; }
                    if (b->ap_on) {
                        u32 ph = (k - b->ap_k0) % 720u, trial = (k - b->ap_k0) / 720u;
                        int var = (int)((trial + (u32)b->slot) % 6u) + 1, g, z;
                        if (ph < 520u) { f->in[5] = 0; f->in[9] = 0; }
                        if (ph < 120u) {
                            f->in[8] = (uint8_t)((f->in[8] & 0xF0u) | 1u); /* N */
                            f->in[6] = 255;
                            f->in[7] = 0;
                            b->ap_g = 1;
                        } else if (ph < 520u) {
                            if (ph == 120u) {
                                b->ap_x = ow->pos.x; b->ap_z = ow->pos.z; b->ap_y = ow->pos.y; b->ap_ok = v < 1.0;
                                for (z = 0; z < 40; z++) b->ap_v[z] = -1.0;
                            }
                            if (var <= 5) g = var;
                            else {
                                g = b->ap_g < 1 ? 1 : b->ap_g;
                                if (g < 4 && v >= 0.85 * s_map.vm.gear_speed[g + 1] * vm) g++;
                                else if (g == 4 && v >= s_map.vm.g5_up * vm) g = 5;
                                else if (g > 1 && g <= 4 && v < 0.6 * s_map.vm.gear_speed[g] * vm) g--;
                                else if (g == 5 && v < s_map.vm.g5_down * vm) g = 4;
                            }
                            b->ap_g = g;
                            f->in[8] = (uint8_t)((f->in[8] & 0xF0u) | (uint8_t)(g + 1));
                            f->in[6] = 0;
                            f->in[7] = 255;
                            if ((ph - 120u) % 10u == 9u) b->ap_v[(ph - 120u) / 10u] = v;
                            if (ph == 519u && b->ap_ok && b->ap_logn++ < 400u) {
                                double dx = ow->pos.x - b->ap_x, dz = ow->pos.z - b->ap_z;
                                char ln[400];
                                int o = 0;
                                for (z = 0; z < 40; z++) o += _snprintf_s(ln + o, sizeof ln - (size_t)o, _TRUNCATE, " %.1f", b->ap_v[z]);
                                HLOG_I("LOCBOT-DIAG: Anfahr B%d vt=%d vmax=%.1f var=%d weg=%.0f dy=%.1f v=%s", b->slot, b->vt, vm, var, sqrt(dx * dx + dz * dz),
                                       ow->pos.y - b->ap_y, ln);
                            }
                        }
                    }
                }
                if (g_cfg.loc_bots_gearprobe == 1 && (f->in[8] & 0x0Fu) >= 2u) { /* DIAG nur Solo-Labor: Gang erzwingen, Vollgas */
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
                           "weg=%d/%d wp=(%.0f,%.0f) fein=%d/%d fwp=(%d,%d) ausw=%d/%d park=%d vorf=%d lenk=%d dodge=%d ziel=(%.0f,%.0f) wf=%.2f wh=%.2f wv=%.1f y=%.1f nw=%d pk=%d pb=%d av=%d",
                           b->slot, k, s_world.own.pos.x, s_world.own.pos.z, s_world.own.hull_yaw, s_world.own.vel.x, s_world.own.vel.z,
                           (int)(f->in[8] & 0x0F) - 1, f->in[7], f->in[6], (int)(int8_t)f->in[9], st->intent, st->unstuck_phase,
                           st->path_i, st->path_n, wp.x, wp.z, st->fine_i, st->fine_n,
                           st->fine_n > st->fine_i ? st->fine_wp[st->fine_i][0] : 0, st->fine_n > st->fine_i ? st->fine_wp[st->fine_i][1] : 0,
                           st->avoid_side, st->avoid_until > (int)k ? st->avoid_until - (int)k : 0, st->park_since, st->yield_since,
                           st->steer_until > (int)k, st->evade_until > (int)k, st->goal.x, st->goal.z, st->dbg_face, st->dbg_head, st->dbg_speed, s_world.own.pos.y,
                           st->dbg_nw, st->dbg_park, st->park_block >= 0 ? (int)k - st->park_block : -1, st->dbg_av); /* W891 DIAG av */
                }
                if (g_cfg.loc_bots_projdiag == 2 && b->t_run && (k % 10u) == 0u && b->st.target >= 0 && b->st.target < BOT_MAX_VT &&
                    s_world.vt[b->st.target].present) { /* DIAG W808 nur Labor: Lock-Lage je 0,5 s (Ziel, Lock, Kandidat, Arm gegen Peilung/Hoehe, Knopf) */
                    const bot_state *st = &b->st;
                    const bot_vt *tv = &s_world.vt[st->target];
                    double dx = tv->pos.x - s_world.own.pos.x, dz = tv->pos.z - s_world.own.pos.z, dd = sqrt(dx * dx + dz * dz);
                    HLOG_I("LOCBOT-LK B%d k=%u tgt=%d seen=%d d=%.0f lock=%d cand=%d e_gier=%+.3f arm_rel=%+.3f nolock=%d cool=%d knopf=%d fss=%d am=%d as=%d",
                           b->slot, k, st->target, (int)((st->seen >> st->target) & 1u), dd, s_world.own.lock_target, s_world.own.lock_cand,
                           lb_wrap(s_world.own.aim_yaw - atan2(dx, dz)), lb_wrap(s_world.own.aim_yaw - s_world.own.hull_yaw),
                           st->nolock_since >= 0 ? (int)k - st->nolock_since : -1, st->lock_cool, bot_cmd_button(&st->last_cmd, BOT_BTN_LOCK),
                           s_world.own.fss, s_world.own.active_main, s_world.own.active_sub);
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
    if (g_cfg.loc_bots_human_m < 0) bd = (double)-g_cfg.loc_bots_human_m; /* DIAG W808: Querfahrt-Variante (unten) */
    for (i = 0; i < BOT_MAX_VT && g_cfg.loc_bots_human_m < 0; i++) {
        double dx, dz, d;
        if (!((s->seen >> i) & 1u)) continue;
        dx = s_world.vt[i].pos.x - s_world.own.pos.x;
        dz = s_world.vt[i].pos.z - s_world.own.pos.z;
        d = sqrt(dx * dx + dz * dz);
        if (d < bd) { bd = d; best = i; }
    }
    if (best < 0) return;
    if (g_cfg.loc_bots_human_m < 0) {
        /* DIAG W808 (loc_bots_human_m < 0): quer fahrendes Ziel - ab |Wert| m vor einem sichtbaren Gegner Rumpf quer zur Peilung (naehere Seite),
         * 2. Gang, Vollgas, Abzug gehalten */
        double br = atan2(s_world.vt[best].pos.x - s_world.own.pos.x, s_world.vt[best].pos.z - s_world.own.pos.z);
        double e1 = lb_wrap(br + 1.5707963 - s_world.own.hull_yaw), e2 = lb_wrap(br - 1.5707963 - s_world.own.hull_yaw);
        double e = fabs(e1) < fabs(e2) ? e1 : e2;
        int tv = (int)(-e * 250.0); /* LoC: Drehhebel > 0 dreht zu -Gier (vm.turn_sign) */
        bot_cmd_set_pedals(cmd, 0, 0, 255);
        bot_cmd_set_gear(cmd, 2);
        bot_cmd_set_turn(cmd, tv > 127 ? 127 : tv < -127 ? -127 : tv);
        bot_cmd_set_button(cmd, BOT_BTN_FIRE_MAIN, 1);
        b->human_ticks++;
        return;
    }
    bot_cmd_set_pedals(cmd, 0, 255, 0);
    bot_cmd_set_turn(cmd, ((k / 60u) & 1u) ? 30 : -30);
    bot_cmd_set_button(cmd, BOT_BTN_FIRE_MAIN, 1);
    b->human_ticks++;
}

/* TEST W731 (nur mit loc_bots_player=7): COMM-Befehle der Testfolge Mensch nach loc_bots_comm_test ("sek:taste:kanal,...", sek ab Hochfahren).
 * Kanal 4 -> Raste 3, Kanal 5 -> Raste 4 (LoC-Tabelle); die Raste bleibt danach stehen, die Taste wird 2 Ticks gehalten. Der Satz geht wie
 * eine echte Eingabe in den Satzpuffer (Befehls-Tick der Bots im naechsten Tick). Keine echten Eingaben, nichts aufgezeichnet. */
static void lb_comm_test(lb_bot_t *b, bot_cmd *cmd, u32 k)
{
    const char *p = g_cfg.loc_bots_comm_test;
    if (!p[0] || !b->t_run) return;
    while (*p) {
        int sec = 0, key = 0, ch = 0;
        u32 t0;
        if (sscanf_s(p, "%d:%d:%d", &sec, &key, &ch) == 3 && key >= 1 && key <= 4 && (ch == 4 || ch == 5)) {
            t0 = b->t_run + (u32)(sec > 0 ? sec : 0) * 20u;
            if (k >= t0) s_lb.comm_raste = ch == 5 ? 4 : 3;
            if (k >= t0 && k < t0 + 2u) bot_cmd_set_button(cmd, BOT_BTN_COMM1 + key - 1, 1);
        }
        p = strpbrk(p, ",;");
        if (!p) break;
        p++;
    }
    bot_cmd_set_tuner(cmd, s_lb.comm_raste);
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
                lb_manip_diag(b, &cmd, k); /* DIAG W890 */
                if (g_cfg.loc_bots_player == 7 && s_world.own.cockpit.running) lb_human_test(b, &cmd, k);
                if ((g_cfg.loc_bots_player == 7 && !g_cfg.loc_bots_human_lock) || lb_nolock(b)) bot_cmd_set_button(&cmd, BOT_BTN_LOCK, 0); /* TEST W735: ohne Lock */
                if (g_cfg.loc_bots_player == 7) lb_comm_test(b, &cmd, k); /* TEST W731 */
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
/* W824 KAMP-K31: Menschen je Platz (Seite relativ zum Host, gewaehlter VT aus dem VT-Block der Lobby N+0x1F70+Platz*0x19C+2,
 * dieselbe Quelle wie lb_prepare beim Missionsstart) fuer den Bot-Plan; unter s_lv_lock, nur Zahlen */
static SRWLOCK s_lv_lock = SRWLOCK_INIT;
static int s_lv_rel[10], s_lv_vt[10], s_lv_me = -1, s_lv_mis = -1;
static DWORD s_lv_ms;
/* W824 K31: Missionsnummer der Lobby wie FUN_000F2260(0) + FUN_000DE1A0 (Quelle der Karte in AddUserPoint,
 * FUN_000F3140): Liste [[0x278850]+0x14] == 2 (System Link): Sitzung N+0x5624 (+0x58 * (s8)[N+0x55E5], ausser
 * [N+0x18] != 0), Index Byte +5; sonst (Live) N+0x6850 bzw. N+0x7984 + 200 * (s8)[N+0x691A], Index Byte +0x90. Index < 27
 * -> Tabelle 0x278858 (int je Index), sonst der Index selbst. -1 = nicht lesbar. Nur lesen, Spiel-Thread. */
#define LB_LISTKIND_PP 0x278850u
#define LB_MISSION_TAB 0x278858u
static int lb_lobby_mission(u32 N)
{
    u32 kp = rd32(LB_LISTKIND_PP), k = kp ? rd32(kp) : 0u, e;
    unsigned kind, own, idx;
    int sel;
    if (!N || !k) return -1;
    kind = rd8(k + 0x14u);
    own = rd8(N + 0x18u);
    if (kind == 0xFFu || own == 0xFFu) return -1;
    if (kind == 2u) {
        sel = (int)(signed char)rd8(N + 0x55E5u);
        e = own ? N + 0x5624u : (u32)((int)(N + 0x5624u) + sel * 0x58);
        idx = rd8(e + 5u);
    } else {
        sel = (int)(signed char)rd8(N + 0x691Au);
        e = own ? N + 0x6850u : (u32)((int)(N + 0x7984u) + sel * 200);
        idx = rd8(e + 0x90u);
    }
    if (idx == 0xFFu) return -1;
    return idx < 27u ? (int)rd32(LB_MISSION_TAB + idx * 4u) : (int)idx;
}
void loc_bot_lobby_note(void)
{
    int occ[10], pside = 0, hs, i, a = 0, e = 0, vt[10], mis;
    u32 N = rd32(LB_NET);
    if (!loc_bot_session() || !lb_lobby_occ(occ, &pside)) return;
    mis = lb_lobby_mission(N);
    hs = lbr_host_side(occ, pside);
    for (i = 0; i < 10; i++) {
        vt[i] = -1;
        if (occ[i] < 0) continue;
        if ((occ[i] & 1) == hs) a++;
        else e++;
        if (N) vt[i] = (int)rd16(N + 0x1F70u + (u32)i * 0x19Cu + 2u);
    }
    AcquireSRWLockExclusive(&s_lv_lock);
    for (i = 0; i < 10; i++) {
        s_lv_rel[i] = occ[i] < 0 ? -1 : (occ[i] & 1) == hs ? LBR_SIDE_ALLY : LBR_SIDE_ENEMY;
        s_lv_vt[i] = vt[i];
    }
    s_lv_me = (int)rd32(LB_ME);
    s_lv_mis = mis;
    s_lv_ms = GetTickCount();
    ReleaseSRWLockExclusive(&s_lv_lock);
    InterlockedExchange(&s_lh_enemy, e);
    InterlockedExchange(&s_lh_br, rd32(LB_GMODE) == 1u);
    InterlockedExchange(&s_lh_ally, a);
    InterlockedExchange((volatile LONG *)&s_lh_ms, (LONG)GetTickCount());
}

int loc_bot_lobby_vts(int rel[10], int vt[10], int *me)
{
    int i, fresh;
    AcquireSRWLockShared(&s_lv_lock);
    fresh = s_lv_ms && GetTickCount() - s_lv_ms < 1500u;
    for (i = 0; i < 10; i++) {
        rel[i] = fresh ? s_lv_rel[i] : -1;
        vt[i] = fresh ? s_lv_vt[i] : -1;
    }
    if (me) *me = fresh ? s_lv_me : -1;
    ReleaseSRWLockShared(&s_lv_lock);
    return fresh;
}

int loc_bot_lobby_mission(void)
{
    int m;
    AcquireSRWLockShared(&s_lv_lock);
    m = s_lv_ms && GetTickCount() - s_lv_ms < 1500u ? s_lv_mis : -1;
    ReleaseSRWLockShared(&s_lv_lock);
    return m;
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
    if (!out || cap <= 0 || !loc_bot_session() || !loc_ls_hooked()) return 0;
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
        out[n].fac = lbr_game_faction(&ros, ros.b[e].side, loc_rule_fac_session()); /* W863 */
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

/* W958 Nachtrag 2 (Nutzer): in der Kampagne ist nur die VT eines Menschen erbeutbar. Nach dem Aufbau der Beuteliste
 * (FUN_000F3010) werden die Eintraege der Bot-Plaetze der letzten Mission entfernt, bevor Anzeige (Debriefing) und
 * VtCapture sie lesen. Nach dem Missionsende, ausserhalb des Lockstep; jeder Client baut nur seine eigene Beute, die
 * Bot-Plaetze kommen aus derselben Liste des Hosts (s_lb bleibt bis zum naechsten Missionsstart). */
#define LB_CAP_BITS 0x5C59ECu  /* Beute-Bits: u32 je (eigener Platz * 0xAE8 + Platz * 4), Bit 31 - j = VT j (FUN_000F3010) */
#define LB_CAP_CNT 0x5C594Cu   /* Zahl der VTs je Platz (+ Platz * 0xAE8), FUN_000F3010 */
static void __cdecl lb_capture_call(void)
{
    u32 mask, cb;
    int k, rm = 0, before = 0, slots[LB_MAXB], ns = 0, camp = loc_rule_fac_session() == LBR_FS_CAMPAIGN;
    char sig[160];
    for (k = 0; k < s_lb.n && k < LB_MAXB; k++) slots[ns++] = s_lb.b[k].slot;
    mask = lce_bot_slot_mask(slots, ns);
    if (camp && mask && g_cfg.loc_test_capture_bot) { /* TEST (W958, nur Beleglaeufe): eigene Beute von VT 0 des ersten Bot-Platzes */
        int me = (int)rd32(LB_ME), s;
        for (s = 0; s <= 9 && !((mask >> s) & 1u); s++) {}
        __try {
            if (me >= 0 && me <= 9 && s <= 9) {
                int n = (int)rd32(LB_CAP_CNT + (u32)s * 0xAE8u);
                *(volatile u32 *)(uintptr_t)(LB_CAP_BITS + (u32)me * 0xAE8u + (u32)s * 4u) |= 0x80000000u;
                HLOG_W("LOCBOT-CAPTURE: TEST loc_test_capture_bot - Beute-Bit VT 0 von Bot-Platz %d gesetzt (VTs dort %d)", s, n);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            HLOG_W("LOCBOT-CAPTURE: TEST Beute-Bit nicht setzbar");
        }
    }
    ((void(__cdecl *)(void))(uintptr_t)LB_FN_CAP)();
    if (!camp || !mask) return; /* Nachtrag 3: nur Kampagne (FUN_000F3010 baut die Liste ohnehin nur dort) */
    sig[0] = 0;
    __try {
        cb = rd32(LB_CAP_PTR);
        if (cb) {
            const uint8_t *e = (const uint8_t *)(uintptr_t)(cb + 0x620u);
            int32_t *cnt = (int32_t *)(uintptr_t)(cb + 0xF80u);
            int j, o = 0;
            for (j = 0; j < LCE_CAP_N && o < (int)sizeof sig - 16; j++, e += 8)
                if (e[0] & 1u)
                    o += _snprintf_s(sig + o, sizeof sig - (size_t)o, _TRUNCATE, " %u:VT%u%s", e[1], *(const uint16_t *)(e + 2),
                                     e[1] < 10u && (mask >> e[1] & 1u) ? "(Bot)" : "");
            before = *cnt;
            rm = lce_capture_filter((uint8_t *)(uintptr_t)(cb + 0x620u), LCE_CAP_N, mask, cnt);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        HLOG_W("LOCBOT-CAPTURE: Beuteliste nicht lesbar - unveraendert");
        return;
    }
    if (rm || before)
        HLOG_I("LOCBOT-CAPTURE: Beuteliste %d Eintraege (Platz:VT%s), %d von Bot-Plaetzen entfernt (Bot-Maske %03X) - nur VTs "
               "von Menschen erbeutbar", before, sig, rm, mask);
}

void loc_bot_install(void)
{
    static const uint8_t k_fiche[5] = {0xE8, 0x65, 0x34, 0xFF, 0xFF}; /* call 0x4FA80 */
    static const uint8_t k_mask[5] = {0xE8, 0xED, 0x47, 0xFF, 0xFF};  /* call 0x50E10 */
    static const uint8_t k_occ1[5] = {0xE8, 0x34, 0x7F, 0xF2, 0xFF};  /* call 0x4F5A0 */
    static const uint8_t k_occ2[5] = {0xE8, 0x1A, 0x7E, 0xF2, 0xFF};  /* call 0x4F5A0 */
    if (s_inst) return;
    if (memcmp((const void *)(uintptr_t)LB_VA_FICHE, k_fiche, 5) || memcmp((const void *)(uintptr_t)LB_VA_MASK, k_mask, 5) ||
        memcmp((const void *)(uintptr_t)LB_VA_OCC1, k_occ1, 5) || memcmp((const void *)(uintptr_t)LB_VA_OCC2, k_occ2, 5)) {
        HLOG_W("LOCBYTES LOCBOT @0x%X/0x%X/0x%X/0x%X: Byte-Mismatch - Bots aus", LB_VA_FICHE, LB_VA_MASK, LB_VA_OCC1, LB_VA_OCC2);
        return;
    }
    lb_put(LB_VA_FICHE, k_fiche, (void *)lb_fiche_call);
    lb_put(LB_VA_MASK, k_mask, (void *)lb_mask_call);
    lb_put(LB_VA_OCC1, k_occ1, (void *)lb_occ_call);
    lb_put(LB_VA_OCC2, k_occ2, (void *)lb_occ_call);
    { /* W958 Nachtrag 2: Beute nur von Menschen (beide Aufrufe von FUN_000F3010, Bytevergleich) */
        static const uint8_t k_cap1[5] = {0xE8, 0xF5, 0xF3, 0xFF, 0xFF}; /* call 0xF3010 @0xF3C16 */
        static const uint8_t k_cap2[5] = {0xE8, 0x7D, 0xBA, 0xFC, 0xFF}; /* call 0xF3010 @0x12758E */
        if (!memcmp((const void *)(uintptr_t)LB_VA_CAP1, k_cap1, 5) && !memcmp((const void *)(uintptr_t)LB_VA_CAP2, k_cap2, 5)) {
            lb_put(LB_VA_CAP1, k_cap1, (void *)lb_capture_call);
            lb_put(LB_VA_CAP2, k_cap2, (void *)lb_capture_call);
        } else {
            HLOG_W("LOCBYTES LOCBOT-CAPTURE @0x%X/0x%X: Byte-Mismatch - Beutefilter aus", LB_VA_CAP1, LB_VA_CAP2);
        }
    }
    s_inst = 1;
    lbl_set_rule_source(lb_rule); /* W803: Anzeige der Presets mit den festen Waffen (Overlay) */
    HLOG_I("LOCBOT: Bots bereit (KI %08X, Missionsstart @0x%X/@0x%X, Conquest @0x%X/@0x%X) - Gegner %d, Verbuendete %d, "
           "Profil %d, Seed %08X; System Link und Xbox-Live-Sitzungen, nur Lockstep",
           bot_version(bot_profile_builtin(g_cfg.loc_bots_skill < 0 ? 0 : g_cfg.loc_bots_skill > BOT_PROFILE_GODLIKE ? BOT_PROFILE_GODLIKE : g_cfg.loc_bots_skill)),
           LB_VA_FICHE, LB_VA_MASK, LB_VA_OCC1, LB_VA_OCC2, g_cfg.loc_bots_enemies, g_cfg.loc_bots_allies, g_cfg.loc_bots_skill,
           g_cfg.loc_bots_seed);
}
