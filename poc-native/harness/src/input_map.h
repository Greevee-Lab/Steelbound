#pragma once
/* input_map.h - Eingabe-Profile: Quelle -> Controller-Element (W76 CTRL-MAP).
 *
 * Quellen: Tastatur (VK, ueber key_down -> Replay-faehig), Maus (relativ +
 * Tasten), XInput-Gamepad (Tasten, Sticks, Trigger, D-Pad). Elemente: alle
 * aus CONTROLLER.md §8 (bi0-38, Aiming/Rotation/Sight, 3 Pedale, Tuner,
 * Gang). Doku: poc-native/docs/EINGABE.md.
 *
 * Harness-unabhaengig (nur C + Win32): kein hlog/hcfg/key_down-Import, alles
 * wird als Snapshot injiziert. Dadurch ist derselbe Code im
 * Vergleichs-Selbsttest (input_selftest.c) prüfbar.
 */
#include <stdint.h>
#include "input_joy.h" /* W221: imap_joy_state_t, IMAP_JOY_MAX */
#include "input_sbc_usb.h" /* W754: SBC_SIGHT_Y_REST */

#ifdef __cplusplus
extern "C" {
#endif

/* 24-Byte-SBC-Block (Layout wie sbc_in_t in hooks_int.h). */
#pragma pack(push, 1)
typedef struct {
    uint16_t buttons[3];
    uint8_t pad1, aiming_x;
    uint8_t pad2, aiming_y;
    uint8_t pad3;
    int8_t rot_lever;
    uint8_t pad4;
    int8_t sight_x;
    uint8_t pad5;
    int8_t sight_y;
    uint8_t pad6, pedal_l;
    uint8_t pad7, pedal_m;
    uint8_t pad8, pedal_r;
    uint8_t tuner, gear;
} imap_block_t;
#pragma pack(pop)

/* W754 VIEWY-CENTER: spielneutraler Block-Wert von sight_y fuer ALLE Eingabearten (Profil-Abbildung: Tastatur, Maus,
 * Gamepad, HOTAS; Original-Controller W749). Das Spiel liest Sicht Y als ~sight_y (SBC_SIGHT_Y_REST): ein Block-Wert 0
 * waere "eine Stufe nach unten", was der LoC-Replay-Viewer (FUN_0002CFB0, ohne Totzone) jedes Bild aufaddiert (#235).
 * Die Profil-Abbildung gibt den Offset o (-127..127, 0 = Ruhe) als o + IMAP_SIGHT_Y_REST aus; das Spiel liest -o:
 * Ruhe 0, Vollausschlag +-127 symmetrisch. Wer die Ruhe des Blocks prueft, vergleicht mit diesem Wert. */
#define IMAP_SIGHT_Y_REST SBC_SIGHT_Y_REST

/* Tastaturabfrage (Hook: key_down aus hooks_bots.c -> Replay-Slots +
 * echte Tastatur; Test: Stub). */
typedef int (*imap_key_fn)(int vk, void *ctx);

/* Gamepad-Zustand (XInput-Abbild, ohne SDK-Abhaengigkeit im Header). */
typedef struct {
    uint16_t buttons; /* Bits IMAP_PAD_* */
    uint8_t lt, rt;   /* Trigger 0..255 */
    int16_t lx, ly, rx, ry; /* Sticks -32768..32767 */
} imap_pad_state_t;

/* Tasten-Bits (Werte wie XINPUT_GAMEPAD_*). */
enum {
    IMAP_PAD_DU = 0x0001, IMAP_PAD_DD = 0x0002,
    IMAP_PAD_DL = 0x0004, IMAP_PAD_DR = 0x0008,
    IMAP_PAD_START = 0x0010, IMAP_PAD_BACK = 0x0020,
    IMAP_PAD_L3 = 0x0040, IMAP_PAD_R3 = 0x0080,
    IMAP_PAD_LB = 0x0100, IMAP_PAD_RB = 0x0200,
    IMAP_PAD_A = 0x1000, IMAP_PAD_B = 0x2000,
    IMAP_PAD_X = 0x4000, IMAP_PAD_Y = 0x8000
};

/* Eingabe-Snapshot fuer einen Poll (Hook fuellt aus key_down/Maus/Pad). */
typedef struct {
    imap_key_fn key;
    void *ctx;
    int replay_active; /* 1 = Replay/Slots aktiv (echte Maus tot) */
    int mouse_live;    /* W341 TEST: 1 = Maus trotz replay_active ueber den echten Pfad (LoC-Testmodus) */
    unsigned frame;    /* Present-Frame (Maus-Einmal-Guard) */
    /* cfg-Gatter (Mausschalter, aus g_cfg): */
    int mouse_aim, mouse_sight, mouse_sens;
    int mouse_invert_x, mouse_invert_y, mouse_buttons;
    /* W132 PAD-ARB: Pad gegen Maus "zuletzt aktives Geraet gewinnt" je Achse (nur wenn
     * die Achse Pad-Quellen hat, ein Pad da ist und die Maus liefert). */
    int pad_arb_dead;   /* Pad-Bewegung > N Spiel-Einheiten holt die Achse */
    int pad_mouse_wake; /* Mausbewegung >= N Hebelstufen holt sie zurueck */
    /* W143: globale Totzonen (0..0.9, aus pad_dz_stick/_trig %); wirken als
     * Untergrenze ueber der Profil-Totzone. 0 = bitgenau alt. */
    float pad_dz_stick, pad_dz_trig;
    /* Gamepad (pollt der Hook pro Frame, s. imap_pad_poll): */
    imap_pad_state_t pad;
    int pad_present; /* 0 = kein Geraet -> Pad-Quellen tragen nichts bei */
    /* W159: Original-Controller als Belegungs-Quelle (SBC:<taste>).
     * Layout wie sbc_state_t: sbc[0] = bi0..15, [1] = bi16..31,
     * [2] = bi32..38. sbc_present = 0 -> SBC-Quellen tragen nichts bei. */
    uint16_t sbc[3];
    int sbc_present;
    /* W79 INPUT-REAL (Spielerbetrieb; Aufrufer ohne diese Felder lassen sie
     * auf 0 = bisheriges Verhalten bitgenau): */
    int mouse_raw;      /* 1 = Maus-Deltas aus raw_dx/raw_dy (Raw Input,
                         * mouse_capture=1) statt GetCursorPos-Differenzen */
    int raw_dx, raw_dy; /* Raw-Input-Zaehler seit dem letzten Poll */
    int real_blocked;   /* 1 = echte Maus (Tasten + Deltas) gesperrt
                         * (Fenster ohne Fokus / Maus freigegeben) */
    int (*real_vk)(int vk); /* echte Maustaste lesen (input_source=1:
                             * Fenster-Nachrichten); NULL = GetAsyncKeyState */
    int mouse_abs;      /* W87 mouse_mode=absolute: Maus-Aiming-Akku behaelt
                         * Bruchteile (m_fx/m_fy, kein Abschneiden kleiner
                         * Deltas); die Vorsteuerung auf das Fadenkreuz macht
                         * der Hook (hooks_input.c). 0 = bitgenau alt */
    /* Akkord-Unterdrueckung (fuellt imap_profile_apply pro Poll: Atome
     * aktiver Akkorde; deren reine Basis-Bindungen schweigen, z. B.
     * feuert LB+RB = Magazin weder Hauptwaffe noch Lock-On). Aufrufer
     * lassen das Feld auf 0. */
    int nsupp;
    struct {
        int kind, code;
    } supp[16];
    /* W221 HOTAS (experimentell): DirectInput-Geraete in den Profil-Slots
     * JOY0..JOY3 (Hook: ijoy_slots_get; Test: simuliert). joy_mask Bit i =
     * Slot i hat ein Geraet; 0 = JOY-Quellen tragen nichts bei. */
    imap_joy_state_t joy[IMAP_JOY_MAX];
    unsigned joy_mask;
    /* W260 MOUSE-WHEEL: aktive Mausrad-Impulse dieses Polls (Bit i =
     * IMAP_WHEEL_UP/DOWN/LEFT/RIGHT; Hook: imouse_wheel_mask, Test:
     * gesetzt). 0 = Mausrad traegt nichts bei (bisheriges Verhalten). */
    unsigned wheel_mask;
    /* W384 (GH #63): in diesem Frame neu begonnene Rasten (Bit wie wheel_mask,
     * nur im ersten Poll des Frames; Hook: imouse_wheel_steps). Tuner und Gang
     * zaehlen ihre Rad-Quellen daraus direkt (1 Schritt je Raste, hoechstens
     * einer je Frame und Richtung) statt ueber die 2+2-Frame-Impulse. */
    unsigned wheel_step;
    /* W271 STICK-RELATIVE: globaler Modus der Pad-/Joystick-Quellen auf dem
     * Zielhebel (aim_x/aim_y gemeinsam): 0 = Position (Standard, bitgleich
     * wie bisher), 1 = relativ ("wie eine Maus": Auslenkung = Geschwindigkeit,
     * integriert in den virtuellen Hebel m_ax/m_ay, Loslassen haelt). Eine
     * Quelle mit ":mode=position|rate" hat Vorrang. stick_aim_rate = Hebel-
     * stufen je Spiel-Frame bei vollem Ausschlag (0 -> 4*25/60), stick_aim_accel
     * 0..4 = Beschleunigung bei gehaltenem Vollausschlag (0 = aus). */
    int stick_aim;
    float stick_aim_rate;
    int stick_aim_accel;
    /* W299 REPLAY: 1 = Maustasten tragen nicht zur Hauptwaffe (bi0) bei (Hook setzt es waehrend einer
     * Spiel-Replay-Wiedergabe mit replay_mouse_exit=0). Andere Maus-Bindungen, Tastatur, Pad, Original-
     * Controller und Joystick bleiben. 0 = bisheriges Verhalten bitgenau. */
    int bi0_nomouse;
    /* W380 LOC-DODGE: Ausweich-Hilfe (slide_assist). > 0 = eine digitale Slide-Step-Belegung (Taste,
     * Maustaste, Pad-Taste) haelt das linke Pedal ab dem Druck mindestens so viele Polls und die beim Druck
     * gewaehlte Drehrichtung ebenso lange (Original: Richtung erst einen Tick nach dem Druck, Loslassen bricht
     * den Schritt ab). 0 = bisheriges Verhalten bitgenau. Analoge Pedale bleiben unberuehrt. */
    int slide_assist;
    /* W552 (GitHub #127) TOGGLE-FOCUS: Kippschalter bi34-38 mit Geraete-Quellen (Joystick/HOTAS, Pad, Original-
     * Controller als Belegungsquelle). Fuellt imap_toggle_dev_eval (Profil-Pfad) vor imap_toggles_apply; Aufrufer
     * ohne diese Felder lassen sie auf 0 = bisheriges Verhalten bitgenau. */
    int tog_ext;         /* 1 = Felder unten gueltig */
    unsigned tog_dev;    /* Bit i: Pegel der Geraete-Quellen (gehalten, solange die Quelle blind ist) */
    unsigned tog_hasdev; /* Bit i: Schalter hat mindestens eine Geraete-Quelle */
    unsigned tog_oth;    /* Bit i: uebrige Quellen (Tasten, Maus, Testfolge 256+bi) gedrueckt */
    unsigned tog_state;  /* Bit i: Belegungsart "Schalter (Zustand)" (Profilzeile tog.state) */
    int tog_blind;       /* Hook: 1 = Geraete-Quellen gelten als blind (Fenster ohne Fokus bei input_focus_only) */
} imap_snap_t;

/* W260 MOUSE-WHEEL: Mausrad-Rasten als Tastenimpulse (Quellen
 * MOUSE:WHEEL_UP/WHEEL_DOWN/WHEEL_LEFT/WHEEL_RIGHT). Je Raste (120 Delta-
 * Einheiten, feine Raeder summiert) ein Impuls: IMAP_WHEEL_ON Spiel-Frames
 * gedrueckt, danach IMAP_WHEEL_OFF Frames los, erst dann die naechste Raste
 * derselben Richtung (mehrere Rasten = mehrere Impulse, kein Dauerdruck).
 * Schreiber imap_wheel_add/_clear (UI-Thread), Leser imap_wheel_step
 * (Spiel-Thread, einmal je Poll; gleicher Frame = gleiches Ergebnis). */
enum { IMAP_WHEEL_UP, IMAP_WHEEL_DOWN, IMAP_WHEEL_LEFT, IMAP_WHEEL_RIGHT,
       IMAP_WHEEL_N };
#define IMAP_WHEEL_ON 2u   /* Frames gedrueckt je Raste */
#define IMAP_WHEEL_OFF 2u  /* Frames los zwischen zwei Rasten */
#define IMAP_WHEEL_MAXQ 8  /* hoechstens so viele Rasten je Richtung im Puffer */
#define IMAP_WHEEL_CODE0 5 /* MOUSEBTN-Code von WHEEL_UP (5..8) */
typedef struct {
    volatile long acc[2];             /* Rest-Delta vertikal/horizontal */
    volatile long pend[IMAP_WHEEL_N]; /* ausstehende Rasten */
    unsigned f0[IMAP_WHEEL_N];        /* Spiel-Thread: Start des Impulses */
    int on[IMAP_WHEEL_N];             /* 1 = Impuls (inkl. Pause) laeuft */
    volatile long cnt[IMAP_WHEEL_N];  /* W384: ausstehende Rasten fuer Zaehler (Tuner/Gang) */
    unsigned stepf;                   /* W384: Frame der letzten Zaehl-Ausgabe */
    int stepv;                        /* W384: stepf gueltig */
    unsigned steps;                   /* W384: Zaehl-Maske dieses Polls */
} imap_wheel_t;
/* horiz = 0: WM_MOUSEWHEEL (+ = hoch), 1: WM_MOUSEHWHEEL (+ = rechts). */
void imap_wheel_add(imap_wheel_t *w, int horiz, int delta);
void imap_wheel_clear(imap_wheel_t *w); /* Puffer + Rest verwerfen */
/* Maske der aktiven Impulse fuer diesen Frame; blocked = 1 verwirft
 * ausstehende Rasten (kein spaeteres Nachfeuern) und liefert 0. */
unsigned imap_wheel_step(imap_wheel_t *w, unsigned frame, int blocked);
/* W384 (GH #63): Zaehl-Maske des letzten imap_wheel_step: je Richtung eine
 * neue Raste, nur beim ersten Poll eines neuen Frames (weitere Polls im
 * selben Frame: 0, damit Zaehler nicht doppelt zaehlen). */
unsigned imap_wheel_steps(const imap_wheel_t *w);

/* W132 PAD-ARB: einachsiger Arbitrierungs-Zustand (gleiche Logik wie
 * imap_arb_t/W128, ein Geraet gegen die Maus). memset(0) = uninitialisiert. */
typedef struct {
    uint8_t owns;  /* 1 = Geraet (Pad) besitzt die Achse, 0 = Maus */
    uint8_t init;
    int ref;       /* Geraete-Stand bei der letzten Maus-Uebernahme */
    int last;      /* Geraete-Stand bei der letzten Geraete-Bewegung */
    float m_last;  /* Mausstellung im vorigen Poll (Hebelstufen) */
    float m_move;  /* Mausbewegung seit der Geraete-Uebernahme */
} imap_arb1_t;

/* Zustand eines Pfades (Gang/Tuner/Toggles/Flanken/Maus-Akku). */
typedef struct {
    uint8_t gear, tuner;
    int prev_qup, prev_qdn, prev_tup, prev_tdn;
    int m_ax, m_ay;     /* Maus-Aiming-Akku (uint8, Mitte 0x7F) */
    int m_sx, m_sy;     /* Maus-Sight-Akku (int8, Mitte 0) */
    unsigned m_step_frame;
    int m_have_last, m_last_x, m_last_y;
    uint8_t tog_latch, tog_prev; /* W79: Kippschalter-Rastzustand (bi34-38) */
    float m_fx, m_fy;   /* W87: Bruchteil des Aiming-Akkus (|f| <= 0,5;
                         * virtueller Hebel = m_ax + m_fx), nur mouse_abs */
    imap_arb1_t pad_arb[4]; /* W132: Pad gegen Maus (aim_x/y, sight_x/y) */
    uint8_t m_aim_src;  /* W87: Bit0/Bit1 = aiming_x/y kam in diesem Poll
                         * von der Maus (Hook darf vorsteuern) */
    int prev_vr_recenter; /* W159: Pegel der Aktion vr_recenter im Vor-Poll */
    int prev_pause;       /* W188: Pegel der Aktion pause (ohne Tasten) im Vor-Poll */
    int prev_feedback_shot;
    int prev_feedback_clip;
    int prev_photo;       /* W195: Pegel der Aktion photo (ohne Tasten) im Vor-Poll */
    uint8_t gear_direct_hit; /* W221: Direktwahl (gear.r/n/1..5, z. B.
                              * Schubhebel-Zonen) war in diesem Poll aktiv;
                              * der Hook laesst auto_gear dann aus */
    /* W271 STICK-RELATIVE (relativer Stick auf dem Zielhebel): */
    unsigned s_frame;     /* letzter integrierter Spiel-Frame */
    uint8_t s_have;       /* 1 = s_frame gueltig */
    uint8_t m_rate_src;   /* Bit0/Bit1 = aim_x/aim_y hat eine relative Quelle
                           * mit Geraet (Hook: Vorsteuerung wie W87) */
    uint8_t m_rate_move;  /* Bit0/Bit1 = relative Quelle hat in diesem Poll
                           * den virtuellen Hebel bewegt */
    int s_hold[2];        /* Frames mit Vollausschlag (Beschleunigung) */
    int prev_aim_center;  /* Pegel der Aktion aim_center im Vor-Poll */
    uint8_t aim_centered; /* 1 = aim_center hat in diesem Poll zentriert */
    int prev_orig_view;   /* W283: Pegel der Aktion orig_view (ohne Tasten) im Vor-Poll */
    int prev_quick_shot;  /* W290: Pegel der Aktion quick_shot (ohne Tasten) im Vor-Poll */
    int prev_net_hud;     /* W374: Pegel der Aktion net_hud (ohne Tasten) im Vor-Poll */
    int prev_bot_menu;    /* W668: Pegel der Aktion bot_menu (ohne Tasten) im Vor-Poll */
    int prev_grain_gif;   /* W756: Pegel der Aktion grain_gif (ohne Tasten) im Vor-Poll */
    /* W380 LOC-DODGE: Ausweich-Hilfe (imap_slide_assist) */
    uint8_t sa_prev;      /* digitale Slide-Belegung im Vor-Poll gedrueckt */
    uint8_t sa_hold;      /* restliche Polls mit gehaltenem Pedal */
    uint8_t sa_age;       /* Polls seit der letzten Drehrichtung != 0 (gesaettigt) */
    int8_t sa_dir;        /* gehaltene Drehrichtung -1/0/+1 */
    int8_t sa_last;       /* letzte Drehrichtung != 0 */
    /* W552 (GitHub #127) TOGGLE-FOCUS (imap_toggle_dev_eval/imap_toggles_apply): */
    uint8_t tog_dlast[5]; /* je Schalter: Bit k = letzter gelesener Pegel der Geraete-Alternative k */
    uint8_t tog_dprev;    /* Geraete-Pegel (tog_dev) im Vor-Poll */
    uint8_t tog_lvlchg;   /* in diesem Poll vom Geraete-Zustand gesetzte Schalter (Belegungsart Zustand) */
} imap_state_t;

void imap_state_init(imap_state_t *st); /* gear=8(N), tuner=0, Akkus Mitte */
/* W341/W396: Maus-Akkus zur Mitte (Zielhebel 0x7F, Sicht 0), beim Wechsel Mission <-> Menue in LoC. LoC dreht den
 * Kopf mit der Rate des Sichthebels; ein Sicht-Rest aus der letzten Mission drehte ihn sonst bis zum Anschlag. */
void imap_mouse_center(imap_state_t *st);
/* W380 LOC-DODGE: Ausweich-Hilfe nach der Abbildung (dig = digitale Slide-Belegung gedrueckt, hold = Polls,
 * 0 = aus). Haelt Pedal links und die Drehrichtung des Drucks (Rueckblick 2 Polls, neueste Richtung im Fenster
 * gewinnt) fuer hold Polls; laenger gedrueckt = Original. Reine Funktion (Selbsttest). */
void imap_slide_assist(imap_state_t *st, imap_block_t *blk, int dig, int hold);
/* W79 INPUT-REAL (key_toggles=1, nur ohne Replay): die 5 Kippschalter
 * bi34..bi38 (FILT CONTROL, OXYGEN SUPPLY, FUEL FLOW, BUFFER MATERIAL,
 * VT-LOCATION) als Rastschalter wie am Original-Controller: Flanke auf
 * (Taste '1'..'5' ODER bereits abgebildetes Bit, z. B. Profil/Pad) klappt
 * den Schalter um, das Bit bleibt bis zur naechsten Flanke stehen.
 * Rueckgabe: Bitmaske der umgeklappten Schalter (Bit i = bi34+i). */
unsigned imap_toggles_apply(imap_block_t *blk, imap_state_t *st,
                            const imap_snap_t *snap);

/* W552 (GitHub #127) TOGGLE-FOCUS: Geraete-Quellen der Kippschalter getrennt bewerten (vor imap_toggles_apply,
 * gleicher Snapshot wie imap_profile_apply). Eine Alternative mit Pad-, Joystick- oder SBC-Atom ist eine
 * Geraete-Quelle; ist ihr Geraet nicht lesbar (fehlt, Overlay/Chat sperrt, Hook meldet tog_blind), gilt ihr
 * zuletzt gelesener Pegel weiter. So erzeugt ein gehaltener Schalter beim Fokuswechsel, Minimieren, Oeffnen des
 * Menues oder einem kurzen Geraeteausfall keine Flanke mehr. Setzt snap->tog_*.
 * imap_toggles_apply mit tog_ext = 1:
 *  - Taster (umschalten, Standard): Flanke von (uebrige Quellen | Taste | Geraete-Pegel) klappt um.
 *  - Schalter (Zustand, tog.state): Tasten/uebrige Quellen klappen um wie bisher; aendert sich der Geraete-Pegel,
 *    folgt die Rast ihm (an = oben). Nur echte Zustandsaenderungen, keine Flanke beim Wiederkommen.
 * Ohne Geraete-Quelle bleibt alles bitgleich wie bisher.
 * W558 SBC-TOGGLES: Kippschalter, deren Belegung einen echten Kippschalter des Original-Controllers nutzt
 * (SBC:bi34..38, auch im Akkord), gelten automatisch als "Schalter (Zustand)", ausser die Profilzeile tog.pulse
 * waehlt fuer sie ausdruecklich "Taster" (imap_tog_auto_mask). Wirksam: tog.state | (auto & ~tog.pulse). */
void imap_toggle_dev_eval(const struct imap_profile_s *prof, imap_state_t *st, imap_snap_t *snap);
/* W558: Bit i = Kippschalter i+1 hat eine Alternative mit Original-Controller-Kippschalter (SBC:bi34..38). Rein. */
unsigned imap_tog_auto_mask(const struct imap_profile_s *prof);
/* W558: wirksame Belegungsart "Schalter (Zustand)" = tog_state | (auto & ~tog_pulse), Bits 0..4. Rein. */
unsigned imap_tog_state_eff(const struct imap_profile_s *prof);

/* W451 LOC-TOGGLE-SYNC (toggle_assist in Line of Contact, GitHub #87): Schalterpruefung des LoC-Cockpits
 * (Cockpit [0x390CA0 + Spieler*0x374], FUN_000733E0): +0x214 = 1 Pruefung laeuft, +0x220 = 1 Schalterstufe,
 * +0x224+4i Zustand je Schalter: 0 aus, 1 Balken steigt, 2 faellt, 3 fertig, 4 = beim Eintritt schon AN (blinkt
 * rot, FUN_00073260: erst AUS zaehlt). Nach Eject/Respawn steht die Rast noch auf AN -> alle 5 auf 4.
 * Reine Funktion (Selbsttest): v = gelesene Spielwerte, latch = Rast (tog_latch), chg = gerade umgeklappte
 * Schalter (imap_toggles_apply), btn2 = buttons[2] des SBC-Blocks (bi34+i = Bit 2+i). Ein Druck auf einen
 * Schalter in Zustand 4 legt ihn neu um: Rast bleibt AN, das Bit bleibt AUS, bis das Spiel den Schalter auf
 * "aus" fuehrt (Zustand != 4, mindestens IMAP_LOCTOG_MIN Abfragen, hoechstens IMAP_LOCTOG_MAX), dann wieder AN
 * -> Zustand 1. Rueckgabe: Bitmaske der neu umgelegten Schalter (Log). */
#define IMAP_LOCTOG_MIN 2
#define IMAP_LOCTOG_MAX 40
typedef struct {
    int valid;  /* Cockpit des eigenen Spielers gelesen */
    int phase;  /* +0x214 */
    int sub;    /* +0x220 */
    int st[5];  /* +0x224 + 4i */
} imap_loctog_view_t;
typedef struct {
    uint8_t pulse;     /* Bit i: Schalter i liegt im AUS-Puls */
    uint8_t n[5];      /* Abfragen im Puls */
} imap_loctog_t;
unsigned imap_loctog_step(imap_loctog_t *t, const imap_loctog_view_t *v, uint8_t *latch, unsigned chg,
                          uint16_t *btn2);

/* ---- Profil-System ---- */
typedef enum {
    IMAP_A_KEY,     /* code = VK (0..512, inkl. Replay-Virtuals) */
    IMAP_A_MOUSEBTN,/* code 0/1/2 = links/rechts/mitte, 3/4 = X1/X2 (W110),
                     * 5..8 = Mausrad hoch/runter/links/rechts (W260) */
    IMAP_A_PADBTN,  /* code = IMAP_PAD_*-Bit (ohne D-Pad) */
    IMAP_A_PADDPAD, /* code = IMAP_PAD_DU/DD/DL/DR-Bit */
    IMAP_A_PADTRIG, /* code 0/1 = LT/RT als Taste (Schwelle 50 %) */
    IMAP_A_SBC,     /* W159: code = Original-Controller-Taste bi0..38 */
    IMAP_A_JOY      /* W221: code = IMAP_JOY_CODE(slot, typ, idx, lo, hi) */
} imap_atom_kind_t;

/* W221 HOTAS: JOY-Atom-Code. typ 0 = Taste (idx 0..127), 1 = POV-Richtung
 * (idx = pov*4 + 0/1/2/3 = hoch/rechts/runter/links), 2 = Achsen-Zone
 * (idx = Achse 0..7, aktiv bei lo <= Stellung% < hi; 0 % = Minimum,
 * 100 % = Maximum, hi = 100 schliesst ein). */
#define IMAP_JOY_CODE(slot, typ, idx, lo, hi) \
    ((((slot) & 3) << 28) | (((typ) & 3) << 24) | (((idx) & 0xFF) << 14) | \
     (((lo) & 0x7F) << 7) | ((hi) & 0x7F))
#define IMAP_JOY_SLOT(c) (((c) >> 28) & 3)
#define IMAP_JOY_TYP(c) (((c) >> 24) & 3)
#define IMAP_JOY_IDX(c) (((c) >> 14) & 0xFF)
#define IMAP_JOY_LO(c) (((c) >> 7) & 0x7F)
#define IMAP_JOY_HI(c) ((c) & 0x7F)
/* W226 JOY-AXIS-DIR: Achsen-Zone auf invertiertem Weg (":inv=1" an Z+/Z-/
 * zone): Stellung% wird gespiegelt (100 - p), 0 % = Maximum. Freies Bit. */
#define IMAP_JOY_INVF (1 << 22)

typedef struct {
    imap_atom_kind_t kind;
    int code;
} imap_atom_t;

/* Eine Belegungs-Alternative: Atom (+ Optional-Akkord) mit SHIFT-Bedingung.
 * cond: 0 = egal, 1 = nur mit SHIFT, 2 = nur ohne SHIFT. */
typedef struct {
    imap_atom_t a, b;
    int chord; /* 1 = a UND b muessen aktiv sein (z. B. BACK + Taste) */
    int cond;
} imap_chord_t;

#define IMAP_MAX_ALT 4
typedef struct {
    int n;
    imap_chord_t alt[IMAP_MAX_ALT];
} imap_bind_t; /* aktiv = ODER aller Alternativen */

/* Analogquelle (Stick/Trigger) mit Totzone/Kurve/Invertierung. */
typedef struct {
    int src; /* 0=LX 1=LY 2=RX 3=RY 4=LT 5=RT, -1 = unbenutzt;
              * W221: >= 16 = JOY-Achse (16 + slot*8 + achse) */
    float dz;    /* Totzone 0..0.9 (reskaliert) */
    float curve; /* Exponent 0.5..3 (1 = linear) */
    int inv;     /* 1 = invertiert */
    float sens;  /* W221 (nur JOY): Empfindlichkeit 0.1..4 (1 = linear) */
    int half;    /* W221 (nur JOY auf Pedal): 1 = nur positive Haelfte,
                  * 0 = voller Weg (Minimum = 0, Maximum = 255) */
    int amode;   /* W271 (nur aim_x/aim_y, ":mode="): 0 = globaler Schalter
                  * stick_aim, 1 = position, 2 = rate (relativ) */
} imap_analog_t;
#define IMAP_AMODE_GLOBAL 0
#define IMAP_AMODE_POSITION 1
#define IMAP_AMODE_RATE 2
#define IMAP_SRC_JOY 16

typedef struct {
    imap_bind_t neg, pos; /* digitale Endlagen (neg gewinnt bei beiden) */
    int mouse; /* 0 = keine, 1 = Maus-Akku X, 2 = Maus-Akku Y */
    int mouse_sight; /* -1 = egal, 0 = nur Aim-Modus, 1 = nur Sight-Modus */
    imap_analog_t pad[2];
} imap_axis_map_t;

typedef enum {
    IMAP_AX_AIM_X, IMAP_AX_AIM_Y, IMAP_AX_ROT,
    IMAP_AX_SIGHT_X, IMAP_AX_SIGHT_Y,
    IMAP_AX_PEDAL_L, IMAP_AX_PEDAL_M, IMAP_AX_PEDAL_R,
    IMAP_AX_COUNT
} imap_axis_t;

/* W457 LOC-REPLAY-CTRL: Client-Aktionen fuer den Replay-Viewer von Line of Contact (nur waehrend der Wiedergabe,
 * loc_replayctl.c). Reihenfolge = Index in imap_profile_t.lrp[]. */
typedef enum {
    IMAP_LRP_PAUSE = 0, /* "replay_pause"  Pause/Weiter           (SBC F1 = bi22) */
    IMAP_LRP_NEXT,      /* "replay_next"   naechster Spieler      (SBC F2 = bi23) */
    IMAP_LRP_PREV,      /* "replay_prev"   voriger Spieler        (bi23 + Chaff bi18 = rueckwaerts) */
    IMAP_LRP_CAMERA,    /* "replay_camera" Kamera wechseln        (SBC FSS = bi13) */
    IMAP_LRP_SPEED,     /* "replay_speed"  Zeitlupe stufen        (SBC Tank Detach = bi19) */
    IMAP_LRP_HELP,      /* "replay_help"   Bedienhilfe ein/aus    (nur Overlay) */
    /* W882 REPLAY-KAMERA (sb_rcam.h): freie Live-Kamera in Spiel-Replays (SB + LoC, replay_freecam=1). replay_freecam
     * wirkt waehrend jeder Wiedergabe, rcam_* nur bei laufender freier Kamera (dann bekommt das Spiel neutrale
     * Eingaben). Wie die Aktionen oben duerfen sie Tasten mit Spiel-Elementen teilen. */
    IMAP_LRP_FREECAM,   /* "replay_freecam"   freie Kamera an/aus (zurueck zur Spielkamera) */
    IMAP_LRP_CAM_FWD,   /* "rcam_forward" .. "rcam_down": fahren (vor/zurueck/links/rechts/hoch/runter) */
    IMAP_LRP_CAM_BACK,
    IMAP_LRP_CAM_LEFT,
    IMAP_LRP_CAM_RIGHT,
    IMAP_LRP_CAM_UP,
    IMAP_LRP_CAM_DOWN,
    IMAP_LRP_CAM_TURN_L, /* "rcam_turn_left/right", "rcam_look_up/down": schwenken/neigen */
    IMAP_LRP_CAM_TURN_R,
    IMAP_LRP_CAM_LOOK_UP,
    IMAP_LRP_CAM_LOOK_DN,
    IMAP_LRP_CAM_ZOOM_IN, /* "rcam_zoom_in/out": Sichtfeld */
    IMAP_LRP_CAM_ZOOM_OUT,
    IMAP_LRP_CAM_ROLL_L, /* "rcam_roll_left/right": rollen */
    IMAP_LRP_CAM_ROLL_R,
    IMAP_LRP_CAM_FAST,   /* "rcam_fast"/"rcam_slow": Tempo x4 / x0,25 (gehalten) */
    IMAP_LRP_CAM_SLOW,
    IMAP_LRP_CAM_RESET,  /* "rcam_reset": zurueck zur Startpose */
    IMAP_LRP_CAM_DOF,    /* "rcam_dof": Tiefenschaerfe aus -> fest -> Auto-Fokus */
    IMAP_LRP_CAM_FOCUS_N,/* "rcam_focus_near/far": Schaerfeebene naeher/weiter (gehalten) */
    IMAP_LRP_CAM_FOCUS_F,
    IMAP_LRP_CAM_CLEAN,  /* "rcam_clean": saubere Aufnahme (Bedienhilfe, REPLAY-Schriftzug, Logo aus) */
    IMAP_LRP_N
} imap_lrp_t;
#define IMAP_LRP_DEFAULTS { "KEY:P", "KEY:T", "KEY:G", "KEY:PAGEUP", "KEY:PAGEDOWN", "KEY:F1", \
    "KEY:F7, PAD:R3", "KEY:W", "KEY:S", "KEY:A", "KEY:D", "KEY:E", "KEY:Q", "KEY:LEFT", "KEY:RIGHT", "KEY:UP", \
    "KEY:DOWN", "KEY:R, MOUSE:WHEEL_UP, PAD:RB", "KEY:F, MOUSE:WHEEL_DOWN, PAD:LB", "KEY:Z", "KEY:C", "KEY:SHIFT, PAD:A", \
    "KEY:CTRL, PAD:X", "KEY:HOME, PAD:L3", "KEY:B, PAD:Y", "KEY:N, PAD:DL", "KEY:M, PAD:DR", "KEY:H, PAD:B" }
#define IMAP_LRP_NAMES { "replay_pause", "replay_next", "replay_prev", "replay_camera", "replay_speed", "replay_help", \
    "replay_freecam", "rcam_forward", "rcam_back", "rcam_left", "rcam_right", "rcam_up", "rcam_down", "rcam_turn_left", \
    "rcam_turn_right", "rcam_look_up", "rcam_look_down", "rcam_zoom_in", "rcam_zoom_out", "rcam_roll_left", \
    "rcam_roll_right", "rcam_fast", "rcam_slow", "rcam_reset", "rcam_dof", "rcam_focus_near", "rcam_focus_far", \
    "rcam_clean" }
/* W882: erste Aktion der freien Kamera (rcam_*); davor die W457-Aktionen des LoC-Viewers. */
#define IMAP_LRP_RCAM0 IMAP_LRP_FREECAM

typedef struct imap_profile_s { /* W552: Tag fuer die Vorab-Deklaration (imap_toggle_dev_eval) */
    char name[64];
    imap_bind_t btn[39];
    imap_axis_map_t axis[IMAP_AX_COUNT];
    imap_bind_t gear_up, gear_down, tuner_up, tuner_down;
    imap_bind_t gear_direct[7]; /* 0=R 1=N 2..6=1..5 */
    /* W159: Client-Aktion statt Controller-Element: "vr_recenter"
     * (VR: Blick zentrieren) feuert auf der steigenden Flanke. */
    imap_bind_t vr_recenter;
    /* W188 GAME-MENU: Client-Aktion "pause" (Spiel anhalten/fortsetzen,
     * Abschnitt [client]); Tasten wertet das Fenster aus (sb_overlay.c),
     * Pad/Controller-Quellen der Hook (Flanke). */
    imap_bind_t pause;
    /* W195 PHOTO-MODE: Client-Aktion "photo" (Fotomodus oeffnen / Foto aufnehmen,
     * Abschnitt [client], Standard KEY:F12); Tasten wertet das Fenster aus. */
    imap_bind_t photo;
    /* W211: feedback attachments, default F11 (shot) / F9 (5-second clip). */
    imap_bind_t feedback_shot;
    imap_bind_t feedback_clip;
    /* W271: Client-Aktion "aim_center" (Waffenarm zur Mitte: virtueller
     * Hebel von Maus und relativem Stick auf 0x7F, steigende Flanke,
     * Abschnitt [client], Standard unbelegt). */
    imap_bind_t aim_center;
    /* W283 ORIG-KEY-BIND: Client-Aktion "orig_view" (Original-Optik <->
     * eigene Einstellungen live, W278), Abschnitt [client], Standard
     * KEY:SHIFT+KEY:F8. Tasten (auch Umschalt/Strg/Alt + Taste) wertet das
     * Fenster aus, Pad/Controller/Joystick der Hook (Flanke).
     * orig_view_set = 1: Zeile steht im Profil (auch leer = aus); sonst gilt
     * der Rueckfall [overlay] orig_key (imap_orig_view_resolve). */
    imap_bind_t orig_view;
    int orig_view_set;
    /* W290 QUICK-SHOT: Client-Aktion "quick_shot" (Schnell-Screenshot mit den Foto-Einstellungen, Abschnitt
     * [client], Standard KEY:F12; "photo" ist seit W290 KEY:SHIFT+KEY:F12). Tasten (auch mit Zusatztaste)
     * wertet das Fenster aus, Pad/Controller/Joystick der Hook (Flanke). quick_shot_set = 1: Zeile steht im
     * Profil (auch leer = aus). Fehlt sie, gilt der Uebergang aus imap_profile_parse (s. imap_quick_shot_migrate). */
    imap_bind_t quick_shot;
    int quick_shot_set;
    /* W299 REPLAY: Client-Aktion "replay_exit" (laufendes Spiel-Replay beenden, Abschnitt [client], Standard
     * KEY:BACKSPACE). Der Hook wertet sie selbst aus (Pegel, alle Quellen) und drueckt waehrend der
     * Wiedergabe die Hauptwaffe (bi0) - das ist im Spiel-Replay die einzige Abbruchtaste. replay_exit_set = 1:
     * Zeile steht im Profil (auch leer = aus); fehlt sie, gilt der Standard (imap_profile_parse). */
    imap_bind_t replay_exit;
    int replay_exit_set;
    /* W374 LOC-NET-OVERLAY: Client-Aktion "net_hud" (Netz-Overlay an/aus, Abschnitt [client], Standard KEY:F3;
     * Umschalt + dieselbe Taste wechselt die Ecke). Nur Tasten, die wertet das Fenster aus (sb_nethud.c).
     * net_hud_set = 1: Zeile steht im Profil (auch leer = aus); fehlt sie, gilt der Standard. */
    imap_bind_t net_hud;
    int net_hud_set;
    /* W438 CTRL-RESET-040: Client-Aktion "menu_back" = Taste B des virtuellen Menue-Pads in Line of Contact
     * (loc_pad.c, Zurueck in den Netzmenues). Nur Tastatur-Atome/Zusatz+Taste wirken. menu_back_set = 1: Zeile
     * steht im Profil (auch leer = aus); fehlt sie, gilt BACKSPACE bzw. INSERT, wenn START (bi6) auf BACKSPACE
     * liegt (imap_profile_parse). */
    imap_bind_t menu_back;
    int menu_back_set;
    /* W437 LOC-CHAT: Client-Aktion "chat" = Chatzeile oeffnen (nur LoC online; Tasten wertet das Fenster aus,
     * loc_chatnet.c). chat_set = 1: Zeile steht im Profil (auch leer = aus); fehlt sie, gilt ENTER, sofern keine
     * Spieltaste (bi0..bi38) ENTER ohne Zusatztaste nutzt, sonst aus (imap_profile_parse). */
    imap_bind_t chat;
    int chat_set;
    /* W668 BOT-NEXT: Client-Aktion "bot_menu" = Bot-Overlay (nur LoC System Link, ausserhalb der Mission; Tasten wertet
     * das Fenster aus, sb_overlay.c). bot_menu_set = 1: Zeile steht im Profil (auch leer = aus); fehlt sie, gilt Umschalt+F6. */
    imap_bind_t bot_menu;
    int bot_menu_set;
    /* W756 GRAIN-GIF (#228): Client-Aktion "grain_gif" = Bild als 1-Sekunden-GIF mit laufendem Monitor-Korn (sb_grain_gif.h).
     * Standard ohne Belegung (fehlende/leere Zeile = aus), letzte Zeile gewinnt; Tasten wertet das Fenster aus. */
    imap_bind_t grain_gif;
    /* W457 LOC-REPLAY-CTRL: Replay-Aktionen (imap_lrp_t). lrp_set[i] = 1: Zeile steht im Profil (auch leer = aus);
     * fehlt sie, gilt IMAP_LRP_DEFAULTS[i] (imap_profile_parse). Alle Quellen (Tastatur, Pad, SBC, Joystick). */
    imap_bind_t lrp[IMAP_LRP_N];
    int lrp_set[IMAP_LRP_N];
    int has_pad; /* 1 = Profil referenziert Pad-Quellen */
    int has_sbc; /* 1 = Profil referenziert SBC-Quellen */
    /* W221 HOTAS (experimentell): Geraete-Zuordnung je Slot ("joy0 = <Name
     * oder {GUID}>[@k]", leer = k-tes Geraet der Aufzaehlung) und
     * Bitmaske der im Profil benutzten Slots (0 = keine JOY-Quellen ->
     * kein DirectInput, bitgleich wie bisher). */
    char joy_dev[IMAP_JOY_MAX][96];
    unsigned joy_used;
    /* W546 (GitHub #124) GEAR-ZONES: Profilzeile "gear.hyst = h" (0..10, Prozent des Wegs) = Hysterese der
     * Gang-Direktwahl aus Achsen-Zonen (gear.r/n/1..5 = JOYn:<Achse>:zone=lo-hi). 0 = aus (bitgleich wie bisher). */
    int gear_hyst;
    /* W552 (GitHub #127) TOGGLE-FOCUS: Profilzeile "tog.state = 1,3" = Kippschalter 1..5 (bi34..38) mit
     * Belegungsart "Schalter (Zustand)": die Rast folgt dem Zustand der Geraete-Quelle (an = oben/gedrueckt).
     * Bit i = Schalter i+1. 0 = alle "Taster (umschalten)" wie bisher (bitgleich). */
    unsigned tog_state;
    /* W558 SBC-TOGGLES: Profilzeile "tog.pulse = 2" = Kippschalter ausdruecklich "Taster", auch wenn seine Belegung
     * einen Original-Controller-Kippschalter nutzt (sonst automatisch "Schalter (Zustand)"). 0 = keine Zeile. */
    unsigned tog_pulse;
} imap_profile_t;

/* Eingebaute Profile (Fallback, falls Datei fehlt): "keyboard_default",
 * "xbox_pad_default". 0 = ok, -1 = unbekannt. */
int imap_profile_builtin(const char *name, imap_profile_t *out);

/* Profil laden: Datei profiles/<name>.ini (CWD, dann Exe-Ordner) oder
 * direkter Pfad (mit / \ oder .ini-Endung). 0 = Datei, 1 = eingebauter
 * Fallback, -1 = weder Datei noch eingebaut bekannt. */
int imap_profile_load(const char *name_or_path, imap_profile_t *out);
/* W636 INPUT-ONE: Standardprofil (leeres/unbekanntes input_profile, Migration von "(Legacy)"). */
#define IMAP_PROFILE_DEFAULT "default_full"

/* Profiltext parsen (Dateiinhalt, Format s. EINGABE.md). */
int imap_profile_parse(const char *text, const char *name, imap_profile_t *out);

/* Strukturvergleich (Selbsttest: Datei == eingebaut). 0 = gleich. */
int imap_profile_equal(const imap_profile_t *a, const imap_profile_t *b);

/* Profil-Abbildung: Snapshot -> SBC-Block (Zusammenfuehrung: Tasten ODER,
 * Achsen = betragsmaessig groesste Auslenkung, Gleichstand: digital vor
 * Maus vor Pad). */
void imap_profile_apply(imap_block_t *blk, imap_state_t *st,
                        const imap_profile_t *prof, const imap_snap_t *snap);
/* W394 LOC-VIEW-PERFRAME: *out = *st plus noch nicht abgeholte Raw-Deltas
 * dx/dy auf dem Maus-Akku (gleicher Pfad wie der Poll, ohne Nebenwirkung). */
void imap_mouse_preview(const imap_state_t *st, const imap_snap_t *snap,
                        int dx, int dy, imap_state_t *out);
/* W634 LOC-LS-DIRECT: Zielhebel- und Sichtachsen, die der naechste Poll der
 * Profil-Abbildung mit dem jetzigen Eingabestand liefern wuerde (Vorschau je
 * Bild im Render-Thread, gleiche Reihenfolge wie imap_profile_apply: Maus-Akku,
 * relativer Stick, Achsen). Nur auf Kopien: st = Stand nach dem letzten Poll,
 * snap = dessen Snapshot mit den jetzigen Quellen (raw_dx/raw_dy = noch nicht
 * abgeholte Deltas, pad = jetziger Stand, key = nebenwirkungsfreie Abfrage).
 * out = aiming_x, aiming_y (Block-Werte 0..255), sight_x (-127..127), sight_y (-128..126, Ruhe IMAP_SIGHT_Y_REST, W754). */
void imap_profile_axes_preview(const imap_profile_t *prof, const imap_state_t *st,
                               const imap_snap_t *snap, int out[4]);
/* W159: Client-Aktion "vr_recenter" (VR: Blick zentrieren). 1 = steigende
 * Flanke in diesem Poll (Hook ruft sb_vr_recenter("Belegung")), sonst 0.
 * Unbelegt -> 0. Ohne VR wirkt der Aufruf nicht (vr.c prueft vr_mode). */
int imap_action_vr_recenter(const imap_profile_t *prof, imap_state_t *st,
                            const imap_snap_t *snap);
/* W560: Bitmaske (Layout wie sbc_state_t.buttons) der Original-Controller-
 * Tasten, die allein auf vr_recenter liegen (kein Akkord, keine Bedingung).
 * Hook: bei aktivem VR nicht ans Spiel durchreichen. */
void imap_sbc_vr_mask(const imap_profile_t *prof, uint16_t mask[3]);
/* W188: Client-Aktion "pause" - steigende Flanke der Pad-/Controller-
 * Quellen (Tasten-Quellen zaehlen hier nicht: die wertet das Fenster aus,
 * auch waehrend das Spiel steht). Unbelegt -> 0. */
int imap_action_pause(const imap_profile_t *prof, imap_state_t *st,
                      const imap_snap_t *snap);
/* W188: einfache Tasten (KEY ohne Akkord) und Pad-Tasten (PAD-Taste/
 * Steuerkreuz ohne Akkord) einer Bindung. Rueckgabe: Anzahl Tasten. */
int imap_bind_keys(const imap_bind_t *b, int *vks, int cap, unsigned *padmask);
/* W211: feedback actions, non-keyboard rising edges (keyboard in overlay). */
int imap_action_feedback_shot(const imap_profile_t *prof, imap_state_t *st, const imap_snap_t *snap);
int imap_action_feedback_clip(const imap_profile_t *prof, imap_state_t *st, const imap_snap_t *snap);
/* W195: photo, non-keyboard rising edge (like pause). */
int imap_action_photo(const imap_profile_t *prof, imap_state_t *st,
                      const imap_snap_t *snap);
/* W283 ORIG-KEY-BIND: Aktion "orig_view", Pad/Controller/Joystick-Flanke
 * (Tasten wertet das Fenster aus, wie photo). Unbelegt -> 0. */
int imap_action_orig_view(const imap_profile_t *prof, imap_state_t *st,
                          const imap_snap_t *snap);
/* W290 QUICK-SHOT: Aktion "quick_shot", Pad/Controller/Joystick-Flanke (Tasten: Fenster). Unbelegt -> 0. */
int imap_action_quick_shot(const imap_profile_t *prof, imap_state_t *st,
                           const imap_snap_t *snap);
/* W374 LOC-NET-OVERLAY: Aktion "net_hud", Pad/Controller/Joystick-Flanke (Tasten: Fenster). Unbelegt -> 0. */
int imap_action_net_hud(const imap_profile_t *prof, imap_state_t *st, const imap_snap_t *snap);
/* W668 BOT-NEXT: Aktion "bot_menu", Pad/Controller/Joystick-Flanke (Tasten: Fenster). Unbelegt -> 0. */
int imap_action_bot_menu(const imap_profile_t *prof, imap_state_t *st, const imap_snap_t *snap);
/* W756 GRAIN-GIF: Aktion "grain_gif", Pad/Controller/Joystick-Flanke (Tasten: Fenster). Unbelegt -> 0. */
int imap_action_grain_gif(const imap_profile_t *prof, imap_state_t *st, const imap_snap_t *snap);
/* W299 REPLAY: Pegel der Aktion "replay_exit" (alle Quellen inkl. Tastatur). Unbelegt -> 0. */
int imap_action_replay_exit(const imap_profile_t *prof, const imap_snap_t *snap);
#define IMAP_REPLAY_EXIT_DEFAULT "KEY:BACKSPACE"
/* W457 LOC-REPLAY-CTRL: Pegel der Replay-Aktion i (imap_lrp_t; alle Quellen inkl. Tastatur, wie replay_exit).
 * Unbelegt/ungueltig -> 0. Der Aufrufer prueft, ob der LoC-Replay-Viewer laeuft. */
int imap_action_lrp(const imap_profile_t *prof, const imap_snap_t *snap, int i);
/* W457: Name der Replay-Aktion i ("replay_pause" ...) bzw. NULL. */
const char *imap_lrp_name(int i);
/* W457 LOC-REPLAY-CTRL: SBC-Bitnummern (bi) der Direkttasten des Viewers. */
#define LRP_BI_MAIN 0     /* Hauptwaffe: Menuepunkt ausloesen */
#define LRP_BI_PAUSE 22   /* F1 -> Punkt 0 */
#define LRP_BI_PLAYER 23  /* F2 -> Punkt 3 */
#define LRP_BI_CAMERA 13  /* FSS -> Punkt 2 */
#define LRP_BI_SPEED 19   /* Tank Detach -> Punkt 1 */
#define LRP_BI_EXITSEL 15 /* Line Color Change -> Punkt 8 waehlen (Beenden braucht danach die Hauptwaffe) */
#define LRP_BI_BACK 18    /* Chaff gehalten = rueckwaerts */
#define LRP_ITEM_EXIT 8

/* Rein, testbar: SBC-Tasten fuer die Aktionspegel lvl[IMAP_LRP_N] und replay_exit (exit_lvl), sel = gewaehlter
 * Menuepunkt [0x306AA0]. ODER-t in b[3] (bi0..15, 16..31, 32..38). Rueckgabe: Anzahl gesetzter Tasten. */
int imap_lrp_bits(const int lvl[IMAP_LRP_N], int exit_lvl, int sel, uint16_t b[3]);

#define IMAP_NET_HUD_DEFAULT "KEY:F3" /* W374 */
#define IMAP_BOT_MENU_DEFAULT "KEY:SHIFT+KEY:F6" /* W668: wirkt nur ausserhalb der Mission; Umschalt wie orig_view (default_full: F6 = bi24 im Cockpit) */
/* W438 CTRL-RESET-040: Tasten des virtuellen LoC-Menue-Pads (loc_pad.c). prof == NULL: nichts gedrueckt
 * (W636). START folgt bi6, A folgt bi0, B folgt
 * "menu_back" (je nur Tastatur: einfache Tasten und Zusatz+Taste, keine Maus/Pads). Rein, testbar. */
#define IMAP_LPAD_START 1u
#define IMAP_LPAD_A 2u
#define IMAP_LPAD_B 4u
unsigned imap_loc_pad_bits(const imap_profile_t *prof, imap_key_fn key, void *ctx);
#define IMAP_MENU_BACK_DEFAULT "KEY:BACKSPACE"
#define IMAP_MENU_BACK_ALT "KEY:INSERT" /* wenn START (bi6) auf BACKSPACE liegt */
#define IMAP_CHAT_DEFAULT "KEY:ENTER" /* W437: Chatzeile (nur wenn ENTER keine Spieltaste ist) */
/* W437 LOC-CHAT: Schnappschuss neutralisieren (offene Chatzeile): keine Taste, keine Maus, kein Pad/Controller/
 * Joystick. Danach imap_profile_apply wie immer (Rastschalter/Gang/Akku behalten ihren Stand). */
void imap_snap_block_ui(imap_snap_t *snap);
/* W558 SBC-TOGGLES (Nutzerentscheid): offene Chatzeile pausiert nur die Tastatur - Tasten (und Testfolge-Virtuals)
 * tragen nichts bei; Maus, Mausrad, Pad, Original-Controller und Joystick/HOTAS wirken weiter. Tastatur-Rast,
 * Tastatur-Gang und -Tuner behalten ihren Stand (keine Taste = keine Flanke). */
void imap_snap_block_keys(imap_snap_t *snap);
/* W290: Uebergang fuer Profile ohne quick_shot-Zeile (von imap_profile_parse gerufen):
 *   photo genau KEY:F12 (alter Standard) -> photo = KEY:SHIFT+KEY:F12, quick_shot = KEY:F12;
 *   sonst bleibt photo, quick_shot = KEY:F12, wenn F12 (ohne Zusatztaste) frei ist, sonst leer.
 * Rueckgabe 1 = photo umgestellt, 0 = sonst. */
int imap_quick_shot_migrate(imap_profile_t *prof);
/* W283: Tasten einer Bindung fuer die Fenster-Auswertung: einfache KEY-Atome
 * (mods 0) und Akkorde "Umschalt/Strg/Alt + Taste" (mods Bit 0 Shift, 1 Ctrl,
 * 2 Alt, gleiche Bits wie sb_origview). Andere Akkorde zaehlen nicht.
 * Rueckgabe: Anzahl Eintraege (<= cap). */
int imap_bind_key_combos(const imap_bind_t *b, int *vks, int *mods, int cap);
/* W283: 1 = cfg-Wert orig_key ist die Standardbelegung ("SHIFT+F8",
 * Gross/Klein und Leerzeichen egal). */
int imap_orig_key_is_default(const char *orig_key);
/* W283: 1 = Bindung ist genau die Standardbelegung KEY:SHIFT+KEY:F8. */
int imap_orig_view_is_default(const imap_bind_t *b);
/* W283: Quelle der Vergleichstaste festlegen. Profil hat Vorrang, wenn es
 * eine orig_view-Zeile hat - ausser dort steht nur die Standardbelegung und
 * die cfg hat orig_key bewusst geaendert (bestehende cfgs gehen weiter).
 * Rueckgabe 1 = Profil (prof->orig_view gilt), 0 = Rueckfall orig_key
 * (prof->orig_view wird geleert, damit der Hook nichts doppelt ausloest). */
int imap_orig_view_resolve(imap_profile_t *prof, const char *orig_key);
/* W271 STICK-RELATIVE: Standard-Rate (Hebelstufen je Spiel-Frame bei vollem
 * Ausschlag) je Empfindlichkeitsstufe: sens * 25/60 (Stufe 4 = 1,67: Mitte ->
 * Monitorrand, ~25 Stufen, in ~0,5 s). */
#define IMAP_STICK_RATE_PER_SENS (25.0f / 60.0f)
/* Mindest-Totzone relativer Quellen (Drift wuerde sonst integriert). */
#define IMAP_STICK_RATE_DZ 0.05f
/* W193: Tastenname (wie im Profil, z. B. "H", "F9", "0x48") -> VK, -1 = unbekannt */
int imap_key_name(const char *name);

/* ---- W128: Achsen-Arbitrierung "zuletzt aktives Geraet gewinnt" ----
 * Original-Controller (SBC) gegen Maus, je Achse (aim_x, aim_y, sight_x,
 * sight_y). Die Maus liefert auf ihren Achsen jeden Poll eine Stellung
 * (Akku; absolut zusaetzlich Vorsteuerung) - sie ist nie "neutral".
 * Regeln (nur Achsen, die in diesem Poll von der Maus kamen):
 *  - SBC bewegt sich um mehr als dead (Spiel-Einheiten) gegenueber dem
 *    Stand bei der letzten Maus-Uebernahme -> SBC besitzt die Achse.
 *  - Maus bewegt sich (Akku-Summe) um >= wake Hebelstufen, waehrend der
 *    SBC ruht -> Maus besitzt die Achse wieder (SBC-Bewegung > dead setzt
 *    die Summe zurueck = Hysterese).
 * Achsen ohne Maus-Quelle (Tastatur/Pfeile, Bots): alte Regel W75 - SBC nur,
 * wenn der Block im Leerlauf steht. Rein, ohne Geraet testbar. */
#define IMAP_ARB_N 4
typedef struct {
    uint8_t init;
    uint8_t sbc_owns[IMAP_ARB_N];
    int sbc_ref[IMAP_ARB_N];   /* SBC-Stand bei der letzten Maus-Uebernahme */
    int sbc_last[IMAP_ARB_N];  /* SBC-Stand bei der letzten SBC-Bewegung */
    float m_last[IMAP_ARB_N];  /* Mausakku im vorigen Poll */
    float m_move[IMAP_ARB_N];  /* Mausbewegung seit der SBC-Uebernahme */
} imap_arb_t;

typedef struct {
    int cur[IMAP_ARB_N];        /* Blockwert vor SBC (Tastatur/Maus) */
    int idle[IMAP_ARB_N];       /* Leerlaufwert des Blocks (0x7F bzw. 0, Sicht Y IMAP_SIGHT_Y_REST) */
    unsigned mouse_src;         /* Bit i = Achse i kam von der Maus */
    float mpos[IMAP_ARB_N];     /* Mausakku je Achse (Hebelstufen) */
    int sbc[IMAP_ARB_N];        /* SBC-Wert (Spiel-Einheiten) */
    int sbc_center[IMAP_ARB_N]; /* SBC-Neutral (0x80 bzw. 0, Sicht Y SBC_SIGHT_Y_REST) */
    int dead;                   /* SBC-Bewegungsschwelle */
    float wake;                 /* Maus-Bewegungsschwelle */
} imap_arb_in_t;

void imap_arb_axes(imap_arb_t *a, const imap_arb_in_t *in, int out[IMAP_ARB_N]);
/* W132 PAD-ARB: einachsige Arbitrierung Pad gegen Maus (gleiche Logik wie
 * imap_arb_axes). mouse/pad in Offset-Einheiten (0 = neutral), mpos =
 * Mausstellung in Hebelstufen, dead/wake wie W128. Rueckgabe: Gewinner;
 * *wism = 1, wenn die Maus gewann (NULL ok). a = NULL -> Maus. */
int imap_arb_pad1(imap_arb1_t *a, int mouse, int pad, float mpos,
                  int dead, float wake, int *wism);

/* ---- W218 SIMPLE-CONTROLS (Einstellungen, Standard aus) ----
 * Nur Maus/Tastatur/Gamepad; mit aktivem Original-Controller ruft der Hook
 * beides nicht auf. Rein (ohne Spielspeicher), im input_selftest geprueft.
 *
 * W236 AIM-ASSIST (ersetzt die W218-Kopplung Zielhebel -> Drehhebel):
 * imap_aim_assist fuehrt die COCKPIT-SICHT (Sichthebel sight_x/sight_y)
 * dem Waffenarm (Zielhebel) nach. Spielmodell (FUN_00037290 @0x3796F,
 * BERICHT_M2 W236): Der Sichthebel ist eine RATEN-Steuerung, je Spiel-Frame
 * vyaw -= e_x * kv und vpit += pit_dir * e_y * kv mit e_x = sight_x,
 * e_y = sight_y - pit_bias (Mapper: Out = ~sight_y), Totzone |e| <= dz
 * (Missions-Mapper 0x4A3E8: |Out| <= 25,6 -> 0), kv = FOV [0x352290] *
 * [0x26024C] * [0x25FCCC]; Anschlaege vyaw +-pi/2, vpit +-0.611 rad. Der
 * Zielhebel ist eine POSITIONS-Steuerung relativ zum Rumpf (Ziel t =
 * Stufen * sx bzw. sy), das Spiel glaettet ihn (arm += k*(t - arm),
 * k = 0,0625; mit absoluter Maus W87 erreicht arm t im naechsten Frame,
 * k = 1). Das Fadenkreuz steht im Bild um (arm - Sicht) neben der Mitte
 * (Nick: arm - pit_rel*vpit, gemessen pit_rel = -1).
 *   mode 1 "Rand dreht die Sicht": liegt (Arm - Sicht) ueber edge, wird die
 *          Sicht so weit nachgefuehrt, dass das Fadenkreuz genau am Rand
 *          bleibt (Totband = ganzer Bereich innerhalb des Rands, kein
 *          Pendeln).
 *   mode 2 "Waffenarm fest": auf Achsen mit Bit in lock_axes folgt die
 *          Sicht dem Arm vollstaendig (Fadenkreuz in der Bildmitte); am
 *          Sicht-Anschlag bewegt sich nur noch der Arm. Achsen ohne Bit
 *          (Pad/Tasten) verhalten sich wie mode 1.
 * Gesteuert wird auf den Sollwert der Sicht und den fuer das Frameende
 * vorhergesagten Arm (arm + k*(t - arm)); der Arm haengt nicht von der
 * Sicht ab, also kein Regelkreis. Sichthebel = (Soll - Ist)/kv, gerundet,
 * +-127; Reste innerhalb der Totzone werden auf den kleinsten wirksamen
 * Schritt (dz+1) gerundet oder verworfen (unter halbem Schritt) - so
 * entsteht kein Pendeln. Eine eigene Sicht-Eingabe (sight_x != 0 bzw.
 * sight_y != pit_bias, Pfeile/Stick) gewinnt je Achse.
 * Rueckgabe: Bit 0 = X gesteuert, Bit 1 = Y gesteuert (0 = nichts). */
typedef struct {
    float vyaw, vpit;   /* Sicht-Soll [0x35212C] / [0x355F04] (rad) */
    float kv;           /* rad je Sichthebel-Stufe und Spiel-Frame */
    float sx, sy;       /* rad je Zielhebel-Stufe (X -0.015, Y +-0.006136) */
    float arm_x, arm_y; /* Arm geglaettet [0x356D08] / [0x3521BC] (rad) */
    float arm_kx, arm_ky; /* Glaettung je Frame (0,0625; 1 = absolute Maus) */
    int dz;             /* Totzone des Sichthebels im Spiel (25) */
    float yaw_max;      /* Sicht-Anschlag Gierung (pi/2) */
    float pit_max;      /* Sicht-Anschlag Nick (0.611) */
    float edge_x;       /* Rand (rad Arm-Sicht), mode 1 */
    float edge_y;
    int pit_dir;        /* +1/-1: Wirkung e_y auf vpit ([0x346FAC]) */
    int pit_rel;        /* +1/-1: Sicht-Nick im Vorzeichen des Arm-Nicks */
    int pit_bias;       /* sight_y = e_y + pit_bias (Mapper Out = ~sight_y: IMAP_SIGHT_Y_REST); Ruhe = pit_bias */
    unsigned lock_axes; /* mode 2: Bit 0 X, Bit 1 Y (Achse kam von der Maus) */
} imap_assist_in_t;
int imap_aim_assist(imap_block_t *blk, int mode, const imap_assist_in_t *in);

/* imap_autogear: automatischer Gangwechsel. Eingang je Poll: Block nach der
 * Abbildung (Gas = pedal_r, Bremse = pedal_m, Gang = gear 7=R 8=N 9..13 =
 * 1..5), Geschwindigkeit v (Spiel-Einheiten je Frame, vorwaerts +, aus der
 * VT-Position) und Frame-Nummer. Regeln:
 *  - Gas aus N -> 1. Gang.
 *  - Hochschalten, wenn Gas gehalten, mindestens min_hold Frames seit dem
 *    letzten Wechsel und die Geschwindigkeit nicht mehr steigt (Plateau:
 *    Zuwachs ueber win Frames < plat_pct % von v, v > v_min). Die
 *    Plateau-Geschwindigkeit wird je Gang gelernt (vtop).
 *  - Herunterschalten, wenn v unter down_pct % der gelernten
 *    Endgeschwindigkeit des naechstniedrigeren Gangs faellt; nahe Stillstand
 *    zurueck in den 1. Gang.
 *  - Rueckwaerts: Bremse im Stillstand (rev_delay Frames gehalten) -> R;
 *    in R wirkt die Bremse als Gas (pedal_r = Bremse) und Gas bremst bis
 *    zum Stillstand, dann wieder 1. Gang.
 * Schreibt blk->gear (+ Pedale in R) und liefert den neuen Gang; *gear_st
 * (Zustand des Abbildungspfads) wird mitgefuehrt, damit manuelle Flanken
 * (Q/E) danach vom selben Gang aus weiterzaehlen. */
typedef struct {
    uint8_t init;
    unsigned last_frame;  /* letzter ausgewerteter Frame */
    unsigned shift_frame; /* Frame des letzten Wechsels */
    unsigned brake_since; /* Bremse im Stillstand seit Frame (0 = nein) */
    float hist[32];       /* v je Frame (Ring) */
    unsigned nhist;
    float vtop[14];       /* gelernte Endgeschwindigkeit je Gangcode */
    int shifts;           /* Anzahl Wechsel (Diagnose) */
} imap_autogear_t;

typedef struct {
    int min_hold;   /* Frames zwischen Wechseln (Standard 45) */
    int win;        /* Plateau-Fenster in Frames (Standard 15, <= 31) */
    float plat_pct; /* Plateau-Schwelle in % von v (Standard 3) */
    float v_min;    /* Mindest-v fuer Hochschalten (Standard 0,05) */
    float v_stop;   /* |v| darunter = Stillstand (Standard 0,02) */
    float down_pct; /* Herunterschalten unter % von vtop[g-1] (Std. 70) */
    int rev_delay;  /* Frames Bremse im Stillstand bis R (Standard 10) */
    int pedal_on;   /* Pedal gilt als gedrueckt ab (Standard 0x40) */
} imap_autogear_cfg_t;

void imap_autogear_defaults(imap_autogear_cfg_t *c);
int imap_autogear_step(imap_autogear_t *ag, const imap_autogear_cfg_t *c,
                       imap_block_t *blk, uint8_t *gear_st, float v,
                       unsigned frame);

/* W441 LOC-AUTOGEAR: dieselbe Schaltlogik in Line of Contact. Ein Schritt = eine
 * SBC-Abfrage = ein Spieltick (20 Hz, LOC_BOOT W436), Geschwindigkeit in
 * Spieleinheiten (~mm) je Tick. Haltezeit 2,25 s, Plateau-Fenster 1,5 s,
 * 0,3 s Bremse im Stand bis R; Schwellen aus der Messung W441. */
/* Messung W441 (MISSION 00, Gang je 300 Ticks gehalten): Der VT geht mit
 * Schrittzyklus - je Tick 0..60 (Gang 1, Periode ~45 Ticks) bzw. bis ~130
 * (Gang 4, ~25 Ticks), im Mittel 1: ~22, 2: ~36, 3: ~55, 4: ~85, 5: 168
 * (gleichmaessig), R: ~-30. Bremse haelt den VT im selben Tick an. Daher
 * Geschwindigkeit als Mittel ueber 45 Ticks (ein Schrittzyklus Gang 1, Rest-
 * welligkeit +-15 %), Plateau ueber 30 Ticks, beim Bremsen das kurze Mittel
 * ueber 8 Ticks. Abgleich mit der Messung: Hochschalten jeweils nahe der
 * Endgeschwindigkeit des Gangs (BERICHT_M2 W441). */
#define LOC_AG_VMIN 12.0f    /* Mindest-v fuer Hochschalten (Einheiten/Tick, ~55 % von Gang 1) */
#define LOC_AG_VSTOP 5.0f    /* |v| darunter = Stillstand */
#define LOC_AG_JUMP 1000.0f  /* Weg je Tick darueber = Sprung (Eject, Neustart), Verlauf neu */
#define LOC_AG_NLONG 45      /* Ticks fuer das Fahr-Mittel (= Schrittzyklus Gang 1) */
#define LOC_AG_NSHORT 8      /* Ticks fuer das Brems-Mittel */
#define LOC_AG_PLAT_PCT 5.0f /* Plateau: Fahr-Mittel jetzt < 5 % ueber dem der 45 Ticks davor */
void imap_autogear_defaults_loc(imap_autogear_cfg_t *c);

/* W441: Weg je Tick des eigenen VT aus Lage (x/z) und Gier hy, vorzeichenbehaftet
 * (vorwaerts = Richtung (sin hy, cos hy) positiv), Ring der letzten 128 Ticks.
 * Luecke > 30 Schritte oder Sprung > jump je Schritt setzt den Verlauf zurueck;
 * gleicher Schritt zweimal = ohne Wirkung. imap_agvel_avg: Summe der letzten
 * hoechstens nwin Ticks / nwin (Ticks vor Verlauf-Beginn zaehlen als Stillstand -
 * sonst taeuscht ein halber Schrittzyklus am Anfang ein Plateau vor). */
typedef struct {
    float d[128];
    float lx, lz;
    unsigned lstep;
    unsigned n;    /* gefuellte Ticks seit Verlauf-Beginn */
    int have;      /* letzte Lage gueltig */
} imap_agvel_t;
void imap_agvel_push(imap_agvel_t *vl, float x, float z, float hy, unsigned step, float jump);
float imap_agvel_avg(const imap_agvel_t *vl, int nwin);
/* W441: v fuer imap_autogear_step in LoC: Fahr-Mittel, solange nicht gebremst wird;
 * mit wirksamer Bremse (ausser R: Bremse ohne Gas, in R: Gas ohne Bremse) das kurze
 * Mittel - die Bremse haelt den VT sofort an, Stillstand/R ohne 2 s Nachlauf. */
float imap_agvel_loc_v(const imap_agvel_t *vl, const imap_block_t *blk, int pedal_on);
/* W441: Zusatzbedingung fuer das Hochschalten in LoC (1 = erlaubt): zwei volle,
 * nicht ueberlappende Fahr-Mittel (je ein Schrittzyklus), beide im aktuellen Gang
 * (since_shift >= 90 Ticks), steigen um < 5 %. Ohne sie schaltete der Zwei-Instanzen-Lauf A1 bei ~70 % der Gang-Endgeschwindigkeit
 * hoch (Welligkeit verdeckte den Anstieg); der hoehere Gang zieht dann nicht durch
 * (5. Gang ab ~50 faellt auf 35, Pendeln 4-5). Der Aufrufer sperrt sonst nur
 * das Hochschalten (v_min), Runter/Stillstand/R bleiben. */
int imap_agvel_loc_plateau(const imap_agvel_t *vl, unsigned since_shift);

/* ---- Gamepad-Poll (Hook-Seite) ----
 * Laedt xinput1_4 (Fallback 1_3/9_1_0) dynamisch, fragt Port 0..3, cached
 * pro Frame. 1 = Geraet da (*out gueltig), 0 = keins (sauber inaktiv). */
int imap_pad_poll(unsigned frame, imap_pad_state_t *out);
/* W634: jetziger Stand des zuletzt gefundenen Pads ohne den Frame-Cache
 * (Render-Thread, Vorschau je Bild). 1 = gelesen, 0 = kein Pad bzw. Fehler. */
int imap_pad_peek(imap_pad_state_t *out);

#ifdef __cplusplus
}
#endif
