/* loc_lsarb.h - LOC-LOCKSTEP-ARBITER: Pufferregler des Original-Lockstep, nur LoC-Profil.
 *
 * Reines Modul ohne Spielspeicher, Log oder Konfiguration (Selbsttest tests/loc_lsarb_selftest.c + loc_lsarb_cases.c). Die Anbindung an
 * FUN_0001D010 (Thunk @0x1D0BF, Spielvariablen, Log, F3) macht loc_lsarb_game.c.
 *
 * Befund (LoC 1.0, LOC_BOOT §69): FUN_0001D010 baut je Tick den eigenen 0x34-Rahmen. Zwischen 0x1D0BF und 0x1D381
 * liegt die Regelung. Messgroesse ist der Fuellstand q[i] der Empfangsringe ([[0x361708]+0x5180+4i], gesetzt in
 * FUN_0004EDC0, 128 Plaetze je Spieler; der eigene Ring fuellt sich beim Senden, q[self] = Vorlauf L = wirksame
 * Eingabeverzoegerung in Ticks). Nur der Taktgeber (niedrigster aktiver Platz, FUN_00019D10, meist der Host) setzt in
 * seinem Rahmen die Bits 0x40000000 (alle schicken einen Zusatzrahmen: L+1) bzw. 0x10000000 (alle entnehmen einen
 * Rahmen mehr: L-1); jeder Client wendet sie an, wenn er diesen Rahmen entnimmt (FUN_0001D4C0) - also alle im selben
 * Tick. Deshalb ist jede Entscheidung des Taktgebers fuer alle Seiten gleich (synchron), egal was die anderen
 * Clients einstellen.
 *
 * Original (lsarb_orig_step, Referenz fuer den Selbsttest): D = [0x306F04] ist der Soll-Mindestfuellstand; +1 alle
 * 20 Ticks bei Spanne qmax-qmin > 2 (die Spanne enthaelt den eigenen, immer vollsten Ring, misst also die Laufzeit,
 * nicht den Jitter), -1 alle 300..900 Ticks bei Spanne < 2, Grenzen 2..clamp(3*delay0,6,10). Taktgeber: qmin < D in
 * zwei Durchgaengen -> Zusatzrahmen, alle q >= D+1 -> Rahmen weg, danach qmax Ticks Pause. Bei qmax > 45 (@0x1D31D)
 * nimmt der Taktgeber jeden Spieler mit q == qmax aus der Aktiv-Maske seines Rahmens -> FUN_0001C400 auf allen
 * Clients: Spieler entfernt bzw. eigene Mission endet. Der vollste Ring ist der des Taktgebers selbst oder des am
 * besten verbundenen Mitspielers, nie der des zurueckliegenden.
 *
 * Neu (lsarb_tk_step): Vorlauf L direkt regeln. Untergrenze aus gemessener RTT + Jitter (lsarb_need), sonst
 * Lmin = 2 (100 ms). Zusatzrahmen bei wiederholtem Stau des Taktgebers oder L unter der Untergrenze; Rahmen weg nur,
 * wenn der knappste Mitspieler-Ring lange genug Reserve zeigt und kein Stau war, mit wachsender Sperrzeit nach
 * einem Hin und Her (Hysterese). Kein Rauswurf nach Warteschlangenlaenge: grosser Ueberhang wird begrenzt abgebaut
 * (hoechstens ein Rahmen je fast_cd Ticks). Echte Ausfaelle trennt weiter die Stille-Regel des Spiels. */
#pragma once
#include <stdint.h>

#define LSARB_MAXP 10
#define LSARB_HIST 256
#define LSARB_F_EXTRA 0x40000000u
#define LSARB_F_DROP 0x10000000u
#define LSARB_KICK_Q 45 /* Original-Grenze @0x1D31D */
#define LSARB_BF_WIN 600 /* W577 bf_all: Hin und Her = Rauf binnen 30 s nach einem Runter (Pendel im Labor ~20 s) */

typedef struct lsarb_cfg {
    int lmin, lmax;              /* Vorlauf-Grenzen in Ticks (Standard 2, 60) */
    int add_win, add_stalls;     /* Zusatzrahmen, wenn im Fenster add_win Ticks >= add_stalls Stau-Bilder (40, 3) */
    int add_cd;                  /* Pause nach Zusatzrahmen: L + add_cd Ticks (10) */
    int add_max;                 /* Stau-Zusatzrahmen nur bis Untergrenze + add_max (4): ein zu langsamer Mitspieler
                                  * (Rechenleistung) laesst sich mit Puffer nicht beheben, nur mit mehr Verzoegerung */
    int drop_win, drop_rmin;     /* Rahmen weg: Fenster ohne Stau und knappster Ring >= drop_rmin (100, 2) */
    int drop_cd;                 /* Pause nach Rahmen weg (20) */
    int fast_win, fast_rmin;     /* Ueberhang abbauen: Fenster ohne Stau, knappster Ring >= fast_rmin (20, 5) */
    int fast_cd;                 /* Pause beim Abbau (10 = hoechstens 2 Rahmen/s) */
    int hold0, hold_max;         /* Sperrzeit Rahmen-weg nach Zusatzrahmen, waechst x2 bei Hin und Her (100, 1200) */
    int need_add_ms;             /* Untergrenze L = ceil((RTT+2*Jitter + need_add_ms)/100) (50); 0 = RTT nicht nutzen */
    int add_eps, eps_win;        /* W577: Stau-Zusatzrahmen erst ab add_eps getrennten Stau-Phasen in eps_win Ticks
                                  * (Standard 1 = alt; loc_ls_calm=1 setzt 2/600: eine einzelne Spitze hebt nicht an,
                                  * wiederkehrende Spitzen (zweite binnen 30 s) wie bisher) */
    int low_hold;                /* W577 DIAG (Standard 0): Zusatzrahmen wegen L unter der Untergrenze erst, wenn L low_hold Taktgeber-Ticks am
                                  * Stueck darunter liegt (0 = sofort, alt; loc_ls_calm=1: 20 = 1 s). Nach einem Stau liest
                                  * der Taktgeber L kurz eins zu niedrig - das loeste Rauf/Runter aus (Lauf V200) */
    int bf_all;                  /* W577 DIAG: Sperrzeit fuer Rahmen weg waechst nach jedem Hin und Her (auch Zusatzrahmen wegen der
                                  * Untergrenze, Fenster 30 s), nicht nur nach Stau-Zusatzrahmen (0 = alt, Standard; 1 liess
                                  * den Vorlauf im Labor bis zur Kappe steigen) */
    int lsolo;                   /* W643: Vorlauf allein (Solo-Test, ein Spielerplatz, kein Mitspieler-Ring): der Taktgeber baut
                                  * den Start-Vorlauf (delay0 + 2, meist 4..5) bis hierher ab - kein Netz, also kein Puffer
                                  * noetig. 0 = alt (allein nichts regeln). Standard 1 */
    int ep_gap, ep_span;         /* W577: Stau-Ticks mit weniger als ep_gap Ticks Abstand gehoeren zu einer Phase (Standard 1 =
                                  * nur direkt aufeinander folgende; loc_ls_calm=1: 20 = 1 s - ein kurzer Aussetzer staut beim
                                  * Nachliefern mehrmals, Lauf Z_NSP). Die Zwei-Phasen-Regel haelt nur Phasen bis ep_span Ticks
                                  * zurueck (0 = immer; calm: 40 = 2 s), anhaltender Verlust hebt wie bisher an */
    int trace;                   /* W707 DIAG: Spur je Taktgeber-Entscheidung bzw. Vorlauf-Wechsel ins Log (0 = aus, Standard) */
    int pb_win, pb_base, pb_max; /* W707 NET-POLISH: gescheiterte Absenkung merken. Ein "Rahmen weg" (Probe auf Vorlauf L-1)
                                  * gilt als gescheitert, wenn binnen pb_win Ticks ein Zusatzrahmen folgt (Stau bzw. L unter der
                                  * Untergrenze). Danach sperrt der Regler das Absenken auf diese Stufe (und darunter) fuer
                                  * pb_base Ticks, jede weitere gescheiterte Probe verdoppelt bis pb_max; eine gehaltene Probe
                                  * halbiert die Sperre wieder (eine schwankende RTT-Untergrenze hebt sie nicht auf). Anheben bleibt
                                  * unveraendert schnell. 0 = aus (alt); loc_ls_calm=1: 600/1200/9600 (30 s / 60 s / 8 min) */
    int fast_ovh;                /* W868 LOC-LOCKSTEP-PUFFER: schneller Ueberhang-Abbau (fast_*, ohne Sperrzeit) nur, wenn der Vorlauf
                                  * mehr als fast_ovh Ticks ueber der Untergrenze liegt; darunter laeuft das Absenken ueber die
                                  * normale Regel (Sperrzeit hold, Hin-und-Her-Verdopplung, W707-Probe). Sonst baute der schnelle
                                  * Abbau jeden Stau-Zusatzrahmen nach Verlust/Aussetzer ~1 s spaeter wieder ab (Lauf W868: fast
                                  * alle Rahmen-weg bei 300 ms mit Verlust). 0 = aus (alt); loc_ls_calm=1: 4 (= add_max) */
} lsarb_cfg;

typedef struct lsarb_in {
    int npl;                     /* Spielerplaetze [0x3071A0] */
    uint32_t mask;               /* Aktiv-Maske [0x306830] */
    int self;                    /* eigener Platz [0x3071B0] */
    int local;                   /* eigener Spieler [0x306A84] (Nachholen) */
    int q[LSARB_MAXP];           /* Ringfuellstaende */
    uint32_t tick;               /* Spieltick [0x3070F4] */
    uint32_t stall_total;        /* Stau-Bilder gesamt [0x306C34] */
} lsarb_in;

typedef struct lsarb_out {
    uint32_t flags_or;           /* in den eigenen Rahmen: LSARB_F_EXTRA / LSARB_F_DROP */
    uint32_t mask_clear;         /* nur Original: Bits, die aus der Maske fallen (Rauswurf) */
    int steps;                   /* Schritte je Bild ([0x306944], 1 oder 2) */
    int tk_pass;                 /* 1 = Taktgeber-Durchgang in diesem Tick */
    int qmax, qmin, r, lead;     /* Messwerte (r = knappster fremder Ring, -1 ohne Mitspieler) */
} lsarb_out;

/* Original-Variablen (Spielspeicher), fuer die Referenz im Selbsttest */
typedef struct lsarb_ovars {
    int D, delay0, cool, xcnt;
    uint32_t lasttick;
    int have_last;
} lsarb_ovars;

typedef struct lsarb_st {
    uint32_t last_tick, last_stall, last_add, last_drop;
    int have, cd, hold, need;
    uint32_t hn;
    uint8_t hr[LSARB_HIST], hs[LSARB_HIST];
    uint32_t n_add, n_add_rtt, n_drop, n_fast, n_spike; /* Entscheidungen; n_spike = qmax > 45 (Original haette entfernt) */
    uint32_t n_calm;             /* W577: Stau-Zusatzrahmen, die die Phasen-Regel (add_eps) zurueckhielt */
    uint32_t ep_t[8];            /* W577: Beginn der letzten Stau-Phasen (Tick), Ring */
    uint32_t ep_n;
    int in_ep;
    uint32_t ep_first, ep_last;  /* W577: Beginn der laufenden Stau-Phase, letzter Stau-Tick */
    int low_n;                   /* W577: Taktgeber-Ticks am Stueck mit L unter der Untergrenze */
    uint32_t n_low_held;         /* W577: kurze Unterschreitungen ohne Zusatzrahmen */
    uint32_t n_bf;               /* W577: Sperrzeit verdoppelt (Hin und Her erkannt) */
    uint32_t n_solo;             /* W643: Rahmen weg allein (Vorlauf auf lsolo) */
    int pb_lvl;                  /* W707: laufende Probe - Vorlauf nach dem letzten "Rahmen weg" (0 = keine) */
    uint32_t pb_t;               /* ... Tick dieses "Rahmen weg" */
    int pb_block;                /* W707: gesperrte Stufe (Absenken auf <= pb_block gesperrt bis pb_until; 0 = keine) */
    uint32_t pb_until;
    int pb_back;                 /* W707: aktuelle Sperrdauer (Ticks, 0 = keine) */
    int pb_held_on;              /* W707: in dieser Sperre schon ein Absenken zurueckgehalten (Zaehler einmal je Sperre) */
    uint32_t n_pb_fail, n_pb_held; /* W707: gescheiterte Proben / zurueckgehaltene Absenkungen */
    int last_dec;                /* W707: Entscheidung des letzten Taktgeber-Durchgangs (LSARB_DEC_*, nur Diagnose) */
    uint32_t last_sd;            /* W707: Stau-Bilder seit dem vorigen Durchgang (nur Diagnose) */
    uint32_t n_fast_held;        /* W868: Zusatzrahmen, deren schnellen Abbau fast_ovh an die normale Regel verwies (einmal je Zusatzrahmen) */
    uint32_t fh_add;             /* W868: last_add beim letzten Zaehlen von n_fast_held */
} lsarb_st;
/* W707: Entscheidungen (Diagnose-Spur loc_ls_opts trace=1) */
enum { LSARB_DEC_NONE = 0, LSARB_DEC_ADD_STALL, LSARB_DEC_ADD_FLOOR, LSARB_DEC_DROP, LSARB_DEC_FAST, LSARB_DEC_CALM,
       LSARB_DEC_LOWHELD, LSARB_DEC_SOLO, LSARB_DEC_PBHELD, LSARB_DEC_FASTHELD /* W868 */ };

/* W577 NET-JITTER: Aufholen (Original 0x1D232: [0x306944] = 2, wenn qmax-qmin > 1 und der eigene Ring der knappste ist)
 * mit einstellbarem Tempo. Entscheidung je Bild (Bildzaehler [0x306A74] steigt einmal je Bild nach den Schritten,
 * FUN_0002F100); alle Aufrufe im selben Bild liefern denselben Wert. pace 200 = Original (je Aufruf want ? 2 : 1).
 * Sonst Guthaben: je Bild mit Aufholwunsch + (pace-100), ab 100 ein Bild mit zwei Schritten; das erste Bild einer Phase
 * hat immer zwei Schritte (ein Tick Rueckstand wie im Original sofort). Nur lokales Tempo: jeder
 * Tick wird genau einmal gerechnet, nur die Zahl der Ticks je Bild aendert sich (Simulation unveraendert). */
#define LSARB_CU_GAP 10 /* Phase endet nach 10 Bildern ohne Aufholwunsch */
/* Dauert eine Phase laenger als LSARB_CU_ESC Bilder (2 s), steigt das Tempo je LSARB_CU_ESC_STEP Bilder um 25 Prozentpunkte
 * bis 200 (Original): ein dauerhaft zu langsamer Rechner (z. B. 15 statt 20 Ticks/s) holt sonst mit x1,25 nie auf */
#define LSARB_CU_ESC 40
#define LSARB_CU_ESC_STEP 20
typedef struct lsarb_cu {
    uint32_t frame;
    int have, acc, steps, on, off, pace_eff;
    uint32_t ph_n, ph_frames, ph_cur, ph_max, xsteps, want_frames;
} lsarb_cu;
void lsarb_cu_reset(lsarb_cu *cu);
int lsarb_cu_step(lsarb_cu *cu, int pace, uint32_t frame, int want);

/* W577: Pufferwechsel zaehlen - Vorlauf L gilt als gewechselt, wenn er 10 Ticks auf dem neuen Wert bleibt */
#define LSARB_BU_HOLD 10
typedef struct lsarb_bu {
    int have, stable, cand, cnt;
    uint32_t up, dn, up_t, dn_t;
} lsarb_bu;
void lsarb_bu_step(lsarb_bu *b, int L);

void lsarb_cfg_default(lsarb_cfg *c);
/* "k=v,k=v" (Schluessel wie die Feldnamen); unbekannte Schluessel zaehlen als Fehler (Rueckgabe Anzahl) */
int lsarb_cfg_parse(lsarb_cfg *c, const char *s);
void lsarb_reset(lsarb_st *st, const lsarb_cfg *c);
/* Untergrenze aus RTT-Schaetzung (ms, inkl. Jitter-Reserve) mit Hysterese 40 ms nach unten; rtt <= 0 = unbekannt */
int lsarb_need_update(lsarb_st *st, const lsarb_cfg *c, int rtt_eff_ms);
/* Taktgeber suchen (niedrigster aktiver Platz, FUN_00019D10), -1 = keiner */
int lsarb_timekeeper(int npl, uint32_t mask);
/* Gemeinsamer Teil beider Regler: Messwerte, Nachholen (Original-Regel), Taktgeber-Erkennung */
void lsarb_measure(const lsarb_in *in, lsarb_out *o);
/* Original-Regelung 0x1D0BF..0x1D381 als C (Referenz, im Spiel laeuft der Originalcode) */
void lsarb_orig_step(lsarb_ovars *ov, const lsarb_in *in, lsarb_out *o);
/* Neuer Regler: nur im Taktgeber-Durchgang wirksam (o->tk_pass), sonst nur Messung */
void lsarb_tk_step(const lsarb_cfg *c, lsarb_st *st, lsarb_ovars *ov, const lsarb_in *in, lsarb_out *o);
