#pragma once
/* launcher_ctrl.h - Steuerungs-Helfer des Launchers (W78, CTRL-UI).
 * Eingabe-Profile auflisten, SBC-USB-/Gamepad-Status, Belegungs-Modell
 * fuer den Belegungs-Dialog (Namen wie docs/EINGABE.md). ASCII only. */
#include "input_joy.h" /* W221: ijoy_info_t, imap_joy_state_t, IMAP_JOY_MAX */
#include "launcher_cfg.h" /* W419: launcher_settings_t (Export/Import) */

#ifdef __cplusplus
extern "C" {
#endif

/* --- Eingabe-Profile (*.ini im Client-Ordner profiles/) --------------- */
/* Namen ohne Endung, alphabetisch. Rueckgabe = Anzahl (0 = keine).
 * Fehlt der Ordner, ist das kein Fehler (Client: eingebautes keyboard_default). */
int lctrl_input_profiles(const char *client_dir, char names[][64], int max);
/* Pfad profiles/<name>.ini im Client-Ordner. 0 = ok, 1 = ungueltig. */
int lctrl_input_profile_path(const char *client_dir, const char *name,
                             char *out, size_t cap);

/* --- Benutzerprofil-Namen: Datei user_<rest>.ini ---------------------- */
/* rest: 1..40 Zeichen aus [A-Za-z0-9_.-]. 1 = ok, 0 = nein. */
int lctrl_user_rest_ok(const char *rest);
/* Dateiname "user_<rest>.ini" (ohne Pfad). 0 = ok, 1 = ungueltig. */
int lctrl_user_filename(const char *rest, char *out, size_t cap);
/* 1 = mitgeliefertes Standardprofil (nie ueberschreiben). */
int lctrl_name_shipped(const char *name);
/* W282 ISSUE6: Profilname "user_<rest>" -> rest (fuer das Namensfeld des
 * Belegungsdialogs beim Oeffnen eines eigenen Layouts). 1 = ok, 0 = kein
 * gueltiges Benutzerprofil (out leer). */
int lctrl_user_rest_of(const char *profile, char *out, size_t cap);
/* W282 ISSUE6: VK_GAMEPAD_* (0xC3..0xDA, Windows-Tastenmeldungen von
 * Xbox-kompatiblen Geraeten) -> 1; im Lernmodus keine Tastaturquelle. */
int lctrl_vk_is_gamepad(int vk);
/* W283 ORIG-KEY-BIND: Umschalt/Strg/Alt (auch links/rechts) -> 1. */
int lctrl_vk_is_modifier(int vk);
/* W283: 1 = Zeile idx lernt Zusatztaste + Taste als Akkord (KEY:SHIFT+KEY:F8);
 * Vergleichstaste orig_view und (W290) Fotomodus photo / Schnell-Screenshot quick_shot
 * (Fenster wertet Zusatztasten aus). */
int lctrl_bind_combo_row(int idx);
/* W365 BIND-COMBO: 1 = Zeile lernt Zusatztaste + Taste (nicht pause/feedback_*, die das Fenster nur
 * als einfache Taste kennt); combo_row selbst gilt seit W365 fuer alle digitalen Zeilen (Pad-Kombis). */
int lctrl_bind_key_combo_row(int idx);
/* W365: 1 = Zusatztaste + Maustaste (Spiel-Elemente, vr_recenter, aim_center). */
int lctrl_bind_mouse_combo_row(int idx);
/* W560: Sprachschluessel der Rueckfrage beim Belegen einer Original-Controller-Taste in Zeile idx
 * ("gui.bind_sbcwarn_vr" fuer vr_recenter, sonst "gui.bind_sbcwarn"). */
const char *lctrl_bind_sbc_warn_key(int idx);
/* W290: 1 = eine leere Zeile wird als "<name> =" gespeichert (aus, kein Rueckfall/Uebergang im Client):
 * orig_view, quick_shot. */
int lctrl_bind_empty_line_row(int idx);
/* W457: Index der LoC-Replay-Aktion (0..LCTRL_LRP_N-1) bzw. -1. */
int lctrl_bind_lrp_row(int idx);
/* W283: Quelle "KEY:<Zusatz>+KEY:<Taste>" (mod_vk = 0: nur "KEY:<Taste>").
 * Zusatztasten werden auf SHIFT/CTRL/ALT gefaltet (wie der Client). */
void lctrl_key_combo(int mod_vk, int vk, char *out, size_t cap);
/* W283: Standardbelegung der Vergleichstaste (fehlt die Zeile im Profil,
 * setzen die Lader sie; eine leere Zeile "orig_view =" heisst aus). */
#define LCTRL_ORIG_VIEW_DEFAULT "KEY:SHIFT+KEY:F8"
/* W290 QUICK-SHOT: Standardbelegung Schnell-Screenshot / Fotomodus. Fehlt quick_shot im Profil, gilt der
 * Uebergang wie im Client (imap_quick_shot_migrate): photo genau KEY:F12 -> photo Shift+F12, quick_shot F12;
 * sonst quick_shot F12, wenn F12 frei ist. */
#define LCTRL_QUICK_SHOT_DEFAULT "KEY:F12"
/* W299 REPLAY: Standard "Replay beenden" (Client: IMAP_REPLAY_EXIT_DEFAULT). Fehlt die Zeile, gilt er; eine
 * leere Zeile "replay_exit =" heisst aus. */
#define LCTRL_REPLAY_EXIT_DEFAULT "KEY:BACKSPACE"
/* W374 LOC-NET-OVERLAY: Standard "Netz-Overlay" (Client: IMAP_NET_HUD_DEFAULT); leere Zeile heisst aus. */
#define LCTRL_NET_HUD_DEFAULT "KEY:F3"
/* W668 BOT-NEXT: Standard "Bot-Overlay" (Client: IMAP_BOT_MENU_DEFAULT); leere Zeile heisst aus. */
#define LCTRL_BOT_MENU_DEFAULT "KEY:SHIFT+KEY:F6"
/* W438 CTRL-RESET-040: Standard "Menue zurueck" (LoC-Menue-Pad B, Client: IMAP_MENU_BACK_DEFAULT/_ALT). Fehlt die
 * Zeile, gilt BACKSPACE bzw. INSERT, wenn START (bi6) auf BACKSPACE liegt; leere Zeile heisst aus. */
#define LCTRL_MENU_BACK_DEFAULT "KEY:BACKSPACE"
#define LCTRL_MENU_BACK_ALT "KEY:INSERT"
/* W457 LOC-REPLAY-CTRL: Replay-Aktionen von Line of Contact (Namen/Standard wie im Client, IMAP_LRP_NAMES/_DEFAULTS). */
/* W882 REPLAY-KAMERA: dahinter die Aktionen der freien Replay-Kamera (beide Spiele, nur waehrend der Wiedergabe). */
#define LCTRL_LRP_N 28
#define LCTRL_LRP_NAMES { "replay_pause", "replay_next", "replay_prev", "replay_camera", "replay_speed", "replay_help", \
    "replay_freecam", "rcam_forward", "rcam_back", "rcam_left", "rcam_right", "rcam_up", "rcam_down", "rcam_turn_left", \
    "rcam_turn_right", "rcam_look_up", "rcam_look_down", "rcam_zoom_in", "rcam_zoom_out", "rcam_roll_left", \
    "rcam_roll_right", "rcam_fast", "rcam_slow", "rcam_reset", "rcam_dof", "rcam_focus_near", "rcam_focus_far", \
    "rcam_clean" }
#define LCTRL_LRP_DEFAULTS { "KEY:P", "KEY:T", "KEY:G", "KEY:PAGEUP", "KEY:PAGEDOWN", "KEY:F1", \
    "KEY:F7, PAD:R3", "KEY:W", "KEY:S", "KEY:A", "KEY:D", "KEY:E", "KEY:Q", "KEY:LEFT", "KEY:RIGHT", "KEY:UP", \
    "KEY:DOWN", "KEY:R, MOUSE:WHEEL_UP, PAD:RB", "KEY:F, MOUSE:WHEEL_DOWN, PAD:LB", "KEY:Z", "KEY:C", "KEY:SHIFT, PAD:A", \
    "KEY:CTRL, PAD:X", "KEY:HOME, PAD:L3", "KEY:B, PAD:Y", "KEY:N, PAD:DL", "KEY:M, PAD:DR", "KEY:H, PAD:B" }
/* W437 LOC-CHAT: Standard "Chat" (Client: IMAP_CHAT_DEFAULT). Fehlt die Zeile, gilt ENTER, sofern keine Spieltaste
 * (bi0..bi38) ENTER ohne Zusatztaste nutzt, sonst aus; leere Zeile heisst aus. */
#define LCTRL_CHAT_DEFAULT "KEY:ENTER"
#define LCTRL_PHOTO_DEFAULT "KEY:SHIFT+KEY:F12"

/* --- SBC-USB-Status ---------------------------------------------------- */
/* Geraet kurz oeffnen (wie sbc_probe) und wieder schliessen.
 * Rueckgabe 0 = bereit, sonst SBC_ERR_* (input_sbc_usb.h). Text in out. */
int lctrl_sbc_status(char *out, size_t cap);
/* W748: wie lctrl_sbc_status; xpad = 1: unter Wine ist ein Gamepad mit VID/PID des Original-Controllers
 * sichtbar (Linux-Treiber xpad) -> Hinweis statt "keine Bridge". */
int lctrl_sbc_status2(char *out, size_t cap, int xpad);
/* W748 (rein, testbar): Statustext aus Ergebnis von sbc_usb_open, SBC_BRIDGE_* (sbc_bridge_mode) und SBC_BST_*
 * (sbc_bridge_state). Bridge-Modus (Wine oder STEELBOUND_SBC_BRIDGE): Bridge-Texte statt Zadig/WinUSB.
 * Rueckgabe wie lctrl_sbc_status (0 = bereit). */
int lctrl_sbc_status_text(int rc, int bridge_mode, int bridge_state, int xpad, char *out, size_t cap);

/* --- W748: Startbefehle fuer die SBC-Bridge unter Linux (rein, testbar) --- */
#define LCTRL_LX_PLACEHOLDER "/path/to/Steelbound/linux/sbc-bridge.py"
enum { LCTRL_LX_STEAM = 0, LCTRL_LX_LUTRIS, LCTRL_LX_MONITOR, LCTRL_LX_UDEV };
/* POSIX-sh: in einfache Anfuehrungszeichen setzen (' -> '\''), Steuerzeichen abgelehnt. 0 = ok, -1 = nein. */
int lctrl_sh_quote(const char *in, char *out, size_t cap);
/* Befehl fuer kind (Steam-Startoption, Lutris-Pre-Launch, Pruefung, udev-Regel) mit dem Unix-Pfad der
 * mitgelieferten sbc-bridge.py (absolut, sonst Platzhalter). 1 = mit echtem Pfad, 0 = Platzhalter, -1 = Fehler. */
int lctrl_linux_cmd(int kind, const char *bridge_unix, char *out, size_t cap);

/* --- Gamepad (XInput, dynamisch geladen, kein Treiber) ----------------- */
typedef struct {
    unsigned short buttons; /* XInput-Bits (DU=1, DD=2, DL=4, DR=8, ...) */
    unsigned char lt, rt;   /* Trigger 0..255 */
    short lx, ly, rx, ry;   /* Sticks -32768..32767 */
} lctrl_pad_t;
/* XInput-Tastenbits (W365: auch fuer Selbsttests im Dialog). */
#define LCTRL_PB_DU 0x0001
#define LCTRL_PB_DD 0x0002
#define LCTRL_PB_DL 0x0004
#define LCTRL_PB_DR 0x0008
#define LCTRL_PB_START 0x0010
#define LCTRL_PB_BACK 0x0020
#define LCTRL_PB_L3 0x0040
#define LCTRL_PB_R3 0x0080
#define LCTRL_PB_LB 0x0100
#define LCTRL_PB_RB 0x0200
#define LCTRL_PB_A 0x1000
#define LCTRL_PB_B 0x2000
#define LCTRL_PB_X 0x4000
#define LCTRL_PB_Y 0x8000

/* Port 0..3 abfragen. 1 = verbunden (out gueltig), 0 = nein. */
int lctrl_pad_poll(int port, lctrl_pad_t *out);
/* Erster verbundener Port 0..3, -1 = keiner. */
int lctrl_pad_first(lctrl_pad_t *out);
/* Bit -> Name ("A", "DU", ...), NULL bei unbekannt. */
const char *lctrl_pad_button_name(unsigned bit);
/* Live-Zeile: Sticks -1..+1, Trigger 0..1, Tasten. */
void lctrl_pad_format(const lctrl_pad_t *p, char *out, size_t cap);
void lctrl_pad_format_keys(const lctrl_pad_t *p, char *out, size_t cap); /* W632: nur Tasten, ohne Rohwerte */
/* Neu gedrueckte Taste (Flanke prev -> cur, Trigger ab 50 %).
 * 1 = gefunden (Name in name, z. B. "A", "DU", "LT"), 0 = nichts. */
int lctrl_pad_new_press(const lctrl_pad_t *prev, const lctrl_pad_t *cur,
                        char *name, size_t cap);
/* W365 BIND-COMBO: Kombi-Lernen. Erste Taste wartet (pend); zweite Taste bei gehaltener erster ->
 * "ERSTE+ZWEITE"; erste allein losgelassen -> allein. press = neu gedrueckte Quelle (NULL = keine),
 * pend_held = erste noch gehalten. 1 = Ergebnis in out. */
typedef struct {
    char pend[48];
} lctrl_combo_t;
void lctrl_combo_reset(lctrl_combo_t *c);
int lctrl_combo_feed(lctrl_combo_t *c, const char *press, int pend_held, char *out, size_t cap);
/* Pad-Taste ("A", "PAD:LB", "LT") in p gehalten -> 1. */
int lctrl_pad_held(const lctrl_pad_t *p, const char *name);
/* Ein Pad-Takt prev -> cur durch den Kombi-Lerner ("PAD:LB+PAD:X" bzw. "PAD:A"). */
int lctrl_pad_combo_step(lctrl_combo_t *c, const lctrl_pad_t *prev, const lctrl_pad_t *cur, char *out, size_t cap);
/* Ausgelenkte Analogachse (ein Stick > 0.7, Rest ruhig): Name in name
 * ("LX", "LY", "RX", "RY", "LT", "RT"). 1 = gefunden, 0 = nichts. */
int lctrl_pad_deflected(const lctrl_pad_t *p, char *name, size_t cap);
/* W432 HOTAS-AXES: Lernen ab Ruhe mit 20 % des Bereichs je Kanal (Stick
 * 0.4 des Halbwegs, Trigger 51/255); jeder andere Kanal darf hoechstens
 * die Haelfte davon ausgelenkt sein (Diagonale bleibt uneindeutig). Vorher
 * 0.7/0.3 bzw. Trigger 160/40: kurze Drehachsen von Flugsticks im Xbox-
 * Modus und Stickbewegung mit leichtem Nebenweg (> 0.3) lernten nichts.
 * Ruhe bei Schwankung <= 2048 (Stick) bzw. 8 (Trigger) je Abtastung.
 *
 * W312 JOY-CALIB: Pad-Lerner MIT Ruhestellung (wie der Joystick-Lerner).
 * lctrl_pad_deflected wertet absolute Stellungen aus: ein Stick-/Trigger-
 * Kanal, der am Anschlag ruht (Schubhebel/Ruder eines Flugsticks im Xbox-
 * Modus), galt sofort als "ausgelenkt" und wurde fuer JEDES Achsen-Element
 * gelernt (aim_x und aim_y auf dieselbe Achse -> Ziel nur diagonal).
 * Basis nach 3 ruhigen Abtastungen, danach zaehlt die Auslenkung ab Ruhe
 * mit denselben Schwellen (0.7 / 0.3; Trigger 200/40 -> Delta 160/40). */
typedef struct {
    lctrl_pad_t base, prev;
    int settle, have_base;
} lctrl_pad_learner_t;
void lctrl_pad_learner_reset(lctrl_pad_learner_t *L);
/* 1 = Achse erkannt (Name wie lctrl_pad_deflected), 0 = weiter. */
int lctrl_pad_learner_axis(lctrl_pad_learner_t *L, const lctrl_pad_t *cur,
                           char *name, size_t cap);
/* W312: Partner-Element eines 2D-Paars (aim_x <-> aim_y, sight_x <->
 * sight_y), sonst -1. */
int lctrl_axis_partner(int idx);
/* W312: 1 = beide Alternativen lesen dieselbe Analogachse (PAD:LX.. bzw.
 * JOYn:<Achse>, Parameter egal). */
int lctrl_alt_same_axis(const char *a, const char *b);
/* W312: 1 = Element idx hat schon eine Alternative mit derselben Achse wie
 * src (Name des Elements in who). */
int lctrl_bind_axis_used_by(const struct lctrl_bind_s *b, int idx, const char *src);

/* --- Tasten-Namen (wie input_map.c imap_key_code, Rueckrichtung) ------- */
/* VK -> "A", "SPACE", "F5", sonst dezimal ("165"). */
void lctrl_key_name(int vk, char *out, size_t cap);
/* W365 BIND-KEYNAMES: Rueckrichtung zu lctrl_key_name ("SPACE", "F5", "20", "0x14"), -1 = unbekannt. */
int lctrl_key_vk(const char *name);
/* W365: Anzeigename fuer den Dialog ("Caps Lock", "Num 5", "F13", OEM nach Tastaturlayout). Nur Anzeige,
 * das Profil behaelt lctrl_key_name. */
void lctrl_key_disp(int vk, char *out, size_t cap);
/* W365: Quelle -> lesbare Anzeige ("KEY:CTRL+KEY:S" -> "Ctrl + S", "KEY:20" -> "Caps Lock",
 * "PAD:L3" -> Klarname). 1 = weicht vom Rohtext ab (Kombination oder Klarname). */
int lctrl_src_pretty(const char *alt, char *out, size_t cap);

/* --- Belegungs-Modell (ein Profil im Dialog) --------------------------- */
typedef enum {
    LCTRL_DIG,  /* Taste: bi0-38, gear, tuner */
    LCTRL_AXIS, /* Analogachse: aim/rot/sight/pedal */
    LCTRL_NEG,  /* digitale Negativ-Endlage (.neg) */
    LCTRL_POS,  /* digitale Positiv-Endlage (.pos) */
    LCTRL_ACT   /* W159: Client-Aktion (kein Controller-Element) */
} lctrl_kind_t;

typedef struct {
    const char *key;   /* Profil-Schluessel ("bi0", "aim_x.neg", ...) */
    const char *klar;  /* Klarname ("mainweapon", "-" bei Achsen) */
    const char *lkey; /* Sprachschluessel ("bind.bi0"), Anzeige via LT() */
    lctrl_kind_t kind;
} lctrl_elem_t;

#define LCTRL_ELEM_N 110 /* W882: + 22 Aktionen der freien Replay-Kamera; W756: + grain_gif; W668: + bot_menu; W457: + 6 LoC-Replay-Aktionen; W437: + chat; W438: + menu_back; W188: + Client-Aktion pause, W195: + photo, W271: + aim_center, W283: + orig_view, W290: + quick_shot, W299: + replay_exit, W374: + net_hud */
extern const lctrl_elem_t kCtrlElems[LCTRL_ELEM_N];
/* W159: Original-Controller-Tasten als Belegungs-Quellen (SBC:<name>).
 * Kanonische Namen bi0..38, parserstabil wie input_map.c (kBiAlias).
 * bi -> Name ("CHAFF"), NULL bei ungueltig. */
const char *lctrl_sbc_btn_name(int bi);

#define LCTRL_ALT_N 4
typedef struct {
    char alt[LCTRL_ALT_N][96];
    int n_alt;
} lctrl_row_t;

typedef struct lctrl_bind_s {
    lctrl_row_t row[LCTRL_ELEM_N];
    /* W221 HOTAS: Geraete-Zuordnung "joyN = <spec>" je Slot (leer = keine
     * Zeile; dann gilt im Client das N-te aufgezaehlte Geraet). Wird beim
     * Laden/Speichern erhalten (Abschnitt [joystick]). */
    char joy[IMAP_JOY_MAX][96];
    /* W546 (#124) GEAR-ZONES: Profilzeile "gear.hyst = h" (0..10 %, 0 = keine Zeile), wird beim Laden/Speichern
     * und im Export erhalten. */
    int gear_hyst;
    /* W552 (#127) TOGGLE-FOCUS: Profilzeile "tog.state = 1, 3" = Belegungsart je Kippschalter 1..5 (bi34..38):
     * Bit i gesetzt = "Schalter (Zustand)" (Rast folgt dem Geraet, an = oben), sonst "Taster (umschalten)".
     * 0 = keine Zeile (Standard, bitgleich wie bisher). Laden/Speichern und Export/Import erhalten sie. */
    unsigned tog_state;
    /* W558 SBC-TOGGLES: Profilzeile "tog.pulse = 1" = Kippschalter ausdruecklich "Taster", obwohl seine Belegung einen
     * Original-Controller-Kippschalter (SBC:TOGFILTER..TOGVTLOC bzw. bi34..38) nutzt - der gilt sonst automatisch als
     * "Schalter (Zustand)" (Client imap_tog_state_eff). 0 = keine Zeile. */
    unsigned tog_pulse;
} lctrl_bind_t;

/* W552 (#127): Belegungsart der Kippschalter-Zeilen bi34..bi38. get: -1 = keine Kippschalter-Zeile, 0 = Taster
 * (umschalten), 1 = Schalter (Zustand). set: 0 = ok, 1 = keine Kippschalter-Zeile. Rein, testbar.
 * W558: get liefert die wirksame Art (tog.state | automatisch Original-Controller-Schalter & ~tog.pulse); set
 * merkt eine ausdrueckliche Wahl "Taster" fuer einen solchen Schalter in tog_pulse. */
int lctrl_tog_state_get(const lctrl_bind_t *b, int idx);
int lctrl_tog_state_set(lctrl_bind_t *b, int idx, int on);
/* W558: Bit i = Kippschalter-Zeile i+1 hat eine Alternative mit Original-Controller-Kippschalter. Rein. */
unsigned lctrl_tog_auto(const lctrl_bind_t *b);
/* W558: 1 = Quelltext (Alternative, auch Akkord) enthaelt einen Original-Controller-Kippschalter (SBC:TOG..|bi34..38). */
int lctrl_src_sbc_switch(const char *src);
/* W558: 1 = Quelltext enthaelt eine Joystick-Taste (JOYn:Bk), fuer den Hinweis im Belegungsdialog. */
int lctrl_src_joy_button(const char *src);
/* W558: nach dem Belegen der Zeile idx mit src: Original-Controller-Kippschalter -> Art "Schalter mit Zustand"
 * setzen (Rueckgabe 1); Joystick-Taste auf einem Kippschalter mit Art Taster -> 2 (Hinweis zeigen); sonst 0. */
int lctrl_bind_tog_note(lctrl_bind_t *b, int idx, const char *src);
/* "1, 3" aus der Maske (leer bei 0) bzw. Maske aus dem Text (nur Ziffern 1..5 zaehlen). */
void lctrl_tog_state_fmt(unsigned mask, char *out, size_t cap);
unsigned lctrl_tog_state_parse(const char *s);

/* --- W546 (GitHub #124) GEAR-ZONES: Ganghebel aus Zonen einer Achse ------ */
/* Sieben Zonen R, N, 1..5 auf dem Weg einer JOY-Achse (0 % = Minimum bzw. mit inv = Maximum), getrennt durch
 * sechs Grenzen b[0] < ... < b[5] (Prozent). Geschrieben als gear.r/n/1..5 = JOYn:<Achse>:zone=lo-hi[:inv=1]
 * (Client: input_map.c, Direktwahl wie ein Original-Ganghebel; Gang-Automatik setzt dabei aus), dazu
 * gear.hyst. Rein, testbar (Selbsttest W546). */
#define LCTRL_GZ_N 6
#define LCTRL_GZ_MINW 3   /* kleinste Zonenbreite in Prozent */
#define LCTRL_GZ_DETENT 4 /* halbe Breite der Zone N um den Rastpunkt */
typedef struct {
    int slot, axis; /* JOY-Slot 0..3, Achse 0..7 (ijoy_axis_name) */
    int inv;        /* 1 = Weg gespiegelt (Schubhebel "vorn = Minimum") */
    int hyst;       /* Hysterese 0..10 % */
    int b[LCTRL_GZ_N];
} lctrl_gz_t;
/* Standard: R 0-10, N 10-20, 1..5 gleich breit (20-36-52-68-84-100), Hysterese 2 %. */
void lctrl_gz_default(lctrl_gz_t *g, int slot, int axis);
/* 1 = Grenzen gueltig (0 < b0 < ... < b5 < 100, jede Zone >= LCTRL_GZ_MINW), Slot/Achse/Hysterese im Bereich. */
int lctrl_gz_valid(const lctrl_gz_t *g);
/* Rastpunkt: Zone N um pos (+-LCTRL_GZ_DETENT), R darunter, 1..5 gleich breit darueber. 0 = ok, 1 = kein Platz. */
int lctrl_gz_detent(lctrl_gz_t *g, int pos);
/* Gang 0..6 (R, N, 1..5) an Stellung pct (0..100, schon gespiegelt) wie der Client: prev = zuletzt gewaehlter
 * Gang (Hysterese) oder -1. */
int lctrl_gz_gear_at(const lctrl_gz_t *g, float pct, int prev);
/* In die Belegung schreiben: in gear.r/n/1..5 fallen alle JOY-Achsenzonen weg (andere Quellen wie Tasten
 * bleiben), dann je Gang die Zone; gear_hyst = g->hyst. 0 = ok, 1 = ungueltig bzw. Zeile voll. */
int lctrl_gz_apply(lctrl_bind_t *b, const lctrl_gz_t *g);
/* Vorhandenen Ganghebel lesen: 1 = alle sieben Gaenge haben je eine Zone derselben Achse (gleicher Slot, gleiche
 * Richtung), lueckenlos aneinander; sonst 0 (g unveraendert). */
int lctrl_gz_get(const lctrl_bind_t *b, lctrl_gz_t *g);
/* Alle JOY-Achsenzonen aus gear.r/n/1..5 entfernen, gear_hyst = 0. Rueckgabe = Anzahl entfernter Quellen. */
int lctrl_gz_remove(lctrl_bind_t *b);

void lctrl_bind_init(lctrl_bind_t *b);
/* Datei parsen (Semantik wie imap_profile_parse: '#' inline, ';'/'[',
 * element = alt, alt; unbekannt = ignorieren). 0 = ok, 1 = fehlt. */
int lctrl_bind_load_file(const char *path, lctrl_bind_t *b);
/* W182: dasselbe fuer einen Profiltext im Speicher. 0 = ok, 1 = NULL. */
int lctrl_bind_load_text(const char *text, lctrl_bind_t *b);
/* Name -> Index (bi0/bi+N, Klarname, achse[.neg/.pos], gear.*, tuner.*).
 * -1 = unbekannt. */
int lctrl_bind_elem_index(const char *name);
/* Zeile ersetzen ("A, B" oder leer = loeschen). Immer 0. */
int lctrl_bind_set(lctrl_bind_t *b, int idx, const char *alts);
/* Alternative anhaengen. 0 = ok, 1 = voll/doppelt/ungueltig. */
int lctrl_bind_add(lctrl_bind_t *b, int idx, const char *alt);
void lctrl_bind_clear(lctrl_bind_t *b, int idx);
/* "KEY:SPACE, MOUSE:LEFT" (oder "(unbelegt)"). */
void lctrl_bind_row_text(const lctrl_bind_t *b, int idx, char *out,
                         size_t cap);
/* Gleiche Quelle auf mehreren Elementen: je "QUELLE: elem1, elem2".
 * Rueckgabe = Anzahl (0 = keine Konflikte). */
int lctrl_bind_conflicts(const lctrl_bind_t *b, char out[][160], int max);
/* W159: Alternative nutzt eine Original-Controller-Taste? 1 = "SBC:..."
 * (auch im Akkord "+SBC:..."), sonst 0. Jede SBC-Taste hat eine
 * Spielfunktion (CONTROLLER.md S8): Belegung nur mit Warnung. */
int lctrl_bind_alt_is_sbc(const char *alt);
/* W365: Teil der Kombination combo ist anderswo einzeln belegt (Zusatztasten-Familie: CTRL ~ LCTRL).
 * 1 = gefunden (Atom, Zeile); nur Hinweis, die Kombination bleibt erlaubt. */
int lctrl_bind_combo_single_use(const lctrl_bind_t *b, const char *combo, char *atom_out, size_t acap,
                                int *row_out);
/* --- W228 BIND-DIALOG: Darstellungs-Helfer (rein, testbar) ------------- */
/* Gruppe einer Aktion fuer die gegliederte Liste (Reihenfolge = Anzeige):
 * 0 Tasten (bi0-38), 1 Achsen, 2 Tasten fuer Achsen (.neg/.pos), 3 Gaenge,
 * 4 Tuner, 5 Client-Aktionen, 6 freie Replay-Kamera (W882: replay_freecam, rcam_*). -1 = ungueltig. */
#define LCTRL_GROUP_N 7
int lctrl_elem_group(int idx);
/* Achse zu einem Tasten-Helfer ("rot.pos" -> Index von "rot"), sonst -1. */
int lctrl_helper_axis(int idx);
/* Sichtbarkeit im Detailbereich der gewaehlten Aktion (Bitmaske). */
#define LCTRL_VIS_MOUSE 1   /* Maus X/Y: nur Achsen aim_* / sight_* */
#define LCTRL_VIS_JOY 2     /* Joystick-Einstellungen: JOY-Achsenquelle da */
#define LCTRL_VIS_JOYDZ 4   /* Totzone: analoge JOY-Achsenquelle da */
#define LCTRL_VIS_JOYHINT 8 /* Hinweis: Achse ohne JOY-Achsenquelle */
#define LCTRL_VIS_SMODE 16  /* W271: Stick-Modus (aim_x/aim_y mit Stick-/JOY-Achse) */
#define LCTRL_VIS_GEARZ 32  /* W546 (#124): Gang-Direktwahl gear.r/n/1..5 -> Knopf "Ganghebel aus Achse..." */
#define LCTRL_VIS_TOGM 64   /* W552 (#127): Kippschalter bi34..38 -> Knopf "Art: Taster / Schalter (Zustand)" */
unsigned lctrl_bind_detail_vis(const lctrl_bind_t *b, int idx);
/* W271 STICK-RELATIVE: zentrierte Analogquelle (PAD:LX/LY/RX/RY oder analoge
 * JOY-Achse, kein Akkord/Zone) -> 1. */
int lctrl_stick_src(const char *alt);
/* Modus der Stick-Quellen einer Zielhebel-Zeile (aim_x/aim_y): 0 = globaler
 * Schalter, 1 = position, 2 = rate (erste Stick-Quelle zaehlt); -1 = keine
 * Stick-Quelle oder keine Zielhebel-Zeile. */
int lctrl_stick_mode_get(const lctrl_bind_t *b, int idx);
/* Modus in alle Stick-Quellen der Zeile schreiben (0 entfernt ":mode=").
 * 0 = ok, 1 = nicht moeglich. */
int lctrl_stick_mode_set(lctrl_bind_t *b, int idx, int mode);
/* Eine Quelle (Position ai) entfernen, Rest rueckt auf. 0 = ok, 1 = nein. */
int lctrl_bind_remove_alt(lctrl_bind_t *b, int idx, int ai);
/* W282 ISSUE6: leeres Layout - alle Spiel-Elemente (Tasten, Achsen, Gang,
 * Tuner) ohne Quelle; Client-Aktionen (LCTRL_ACT: Pause, Foto, Feedback,
 * VR, Mitte) behalten ihre Tasten. joyN-Zeilen, die danach keine Quelle
 * mehr nutzt, entfallen. Rueckgabe = Anzahl geleerter Elemente. */
int lctrl_bind_clear_game(lctrl_bind_t *b);
/* Konflikte nur fuer eine Aktion: je eigener Quelle die anderen Aktionen
 * mit derselben Quelle. Rueckgabe = Anzahl Eintraege (0 = keine). */
typedef struct {
    int alt;      /* Position der Quelle in der Zeile idx */
    int n;        /* Anzahl anderer Aktionen */
    int other[8]; /* deren Indizes */
} lctrl_conf1_t;
int lctrl_bind_conflicts_for(const lctrl_bind_t *b, int idx,
                             lctrl_conf1_t *out, int max);
/* Als Profil speichern (nur belegte Zeilen + Kopf). 0 = ok, 1 = Fehler. */
int lctrl_bind_save(const char *path, const lctrl_bind_t *b, const char *base,
                    char *err, size_t errcap);

/* --- W221 HOTAS (experimentell): Joystick-Quellen ---------------------- */
/* Lernmodus (rein, testbar): base = Stand beim Start des Lernens, prev =
 * letzter Poll, cur = aktueller Poll. Erkennt neue Taste ("B3"), neue
 * POV-Richtung ("POV1U") oder Achsen-Auslenkung >= 20 % des Bereichs
 * (W432, vorher 40 %) relativ zu base (Schubhebel/Pedale ruhen nicht in
 * der Mitte, zentrierte Achsen erreichen oft nicht das Ende). Auf Achsen-
 * Elementen (idx LCTRL_AXIS) nur Achsen -> analoge Quelle "Z:dz=0.05"
 * (Pedal invertiert, wenn der Weg zum Minimum fuehrt); sonst "Z+"/"Z-"
 * bzw. "Z:zone=lo-hi" (W226-Regeln s. u.). out = Teil hinter "JOYn:".
 * Rueckgabe 1 = Taste, 4 = Zone mit Ruhestellung abgelehnt,
 * 2 = POV, 3 = Achse, 0 = nichts. */
int lctrl_joy_learn(const imap_joy_state_t *base, const imap_joy_state_t *prev,
                    const imap_joy_state_t *cur, unsigned axmask, int npov,
                    int idx, char *out, size_t cap);
/* W226 JOY-AXIS-DIR: verlangte Lern-Richtung je Element: +1 = rechts /
 * Pedal treten / Gas (Wert steigt), -1 = nach vorn/oben (Zielhebel Y,
 * Sicht Y; DirectInput-Minimum), 0 = kein Achsen-Element. Lernen gegen die
 * Richtung setzt inv=1; Pedal aus Mittelstellung zusaetzlich half=1.
 * Tasten/.pos/.neg lernen nur die Richtung ("Z+"/"Z-" bzw. Zone ab halbem
 * Weg), Zonen um die Stellung nur gear.r/n/1..5; eine Zone, die die
 * Ruhestellung enthielte, wird abgelehnt (lctrl_joy_learn Rueckgabe 4). */
int lctrl_joy_dir_expect(int idx);
/* Hinweistext (LT) fuer den Lern-Prompt, NULL = keiner. */
const char *lctrl_joy_dir_hint(int idx);
/* Akkord-'+' wie input_map.c (W226): '+' vor Ende/':'/'+' gehoert zum
 * Namen ("JOY0:Z+"). Zeiger auf das Trenn-'+' oder NULL. */
const char *lctrl_chord_plus(const char *s);
/* W226: Lernmodus ueber mehrere Abtastungen (50 ms): Basis erst nach 3
 * gueltigen, ruhigen Lesungen (Lesefehler = kein Lernen); sind alle Achsen
 * exakt gleich (Startwert vor dem ersten Geraete-Bericht), bestaetigt erst
 * die erste Aenderung je Achse die Basis; steht eine Achse exakt auf
 * einem Endwert und springt in einer Abtastung um > 25 %, gilt der Sprung
 * ebenfalls als erster Bericht (neue Basis). Achse wird erst uebernommen,
 * wenn sie >= 20 % (W432, vorher 40 %) ausgelenkt und 2 Abtastungen ruhig
 * ist (bzw. mit der Spitzenstellung, wenn sie zurueckfedert). */
/* W432 HOTAS-AXES: Schwelle 20 % des Bereichs ab Ruhestellung (vorher 40 %
 * = 80 % des Halbwegs: zentrierte Achsen mit kuerzerem Weg - WingMan X/Y/RZ,
 * Arduino-Potis - wurden nie gelernt). Ruhe gilt bei Schwankung <= 3 % je
 * Abtastung (vorher 1 %: verrauschte Achsen fanden nie eine Basis, dann
 * lernte das Geraet gar nichts, auch keine Tasten); das gemessene Rauschen
 * zaehlt bei Schwelle und Stillstand dazu. */
#define LCTRL_JOY_LEARN_MIN 13107 /* 20 % von 65535 */
#define LCTRL_JOY_STILL 2048      /* ~3 % je Abtastung */
typedef struct {
    imap_joy_state_t base, prev;
    int16_t peak[IJOY_AXES];
    int peakd[IJOY_AXES];
    unsigned unconf, unext;
    int settle, have_base, stable, cand;
    int jit[IJOY_AXES]; /* W432: Rauschen je Achse waehrend der Ruhe */
} lctrl_joy_learner_t;
void lctrl_joy_learner_reset(lctrl_joy_learner_t *L);
/* ok = Lesen erfolgreich. Rueckgabe wie lctrl_joy_learn (0 = weiter). */
int lctrl_joy_learner_step(lctrl_joy_learner_t *L, int ok,
                           const imap_joy_state_t *cur, unsigned axmask,
                           int npov, int idx, char *out, size_t cap);
/* Einzelne JOY-Achsenquelle: 1 = analog ("JOY0:X:dz=.."), 2 = Achse als
 * Taste ("Z+", "Z-", "Z:zone=a-b"), 0 = keine. slot/axis optional. */
int lctrl_joy_src_axis(const char *alt, int *slot, int *axis);
/* Vorschau wie im Client (input_map.c imap_joy_value bzw. Zone): raw =
 * DirectInput-Wert. Analog: *res -1..1 (pedal: 0..1), Rueckgabe 1; Taste:
 * *res 0/1, Rueckgabe 2; 0 = keine JOY-Achsenquelle. */
int lctrl_joy_eval(const char *alt, int pedal, int raw, float *res);
/* Slot fuer Geraet dev (Index in list): passende joyN-Zeile, sonst
 * implizit benutzter Slot (N-tes Geraet), sonst naechster freier Slot mit
 * neuer Zeile joyN = <Produktname>[@k] (bzw. {GUID}). -1 = alle belegt. */
int lctrl_joy_slot_for(lctrl_bind_t *b, const ijoy_info_t *list, int n,
                       int dev);
/* 1 = Profil benutzt Slot (JOYn:/JOY: in irgendeiner Alternative). */
int lctrl_bind_uses_joy_slot(const lctrl_bind_t *b, int slot);
/* 1 = alt ist eine einzelne analoge JOY-Achsenquelle ("JOY0:X:dz=..",
 * kein +/-/zone), slot/axis optional. */
int lctrl_joy_is_axis(const char *alt, int *slot, int *axis);
/* Parameter ":key=wert" lesen (1 = vorhanden) bzw. setzen/ersetzen
 * (val NULL/"" = entfernen). 0 = ok, 1 = passt nicht in cap. */
int lctrl_joy_param_get(const char *alt, const char *key, char *out,
                        size_t cap);
int lctrl_joy_param_set(char *alt, size_t cap, const char *key,
                        const char *val);
/* Lesbar: "JOY1:B3" -> "Joystick 2 Taste 3" (Sprache via LT). 1 = JOY-
 * Quelle, 0 = keine (out unveraendert). */
int lctrl_joy_atom_text(const char *atom, char *out, size_t cap);

/* --- W419 CTRL-EXPORT: Steuerung exportieren / importieren -------------- */
/* Textdatei <profil>.sbcontrols (Format docs/EINGABE.md S8a):
 *   [steelbound_controls]  format, launcher, game (sb|loc), profile
 *   [settings]             steuerungsnahe Werte (feste Liste, lcx_set_check)
 *   [profile]              joyN = Geraet, element = quelle, quelle (wie profiles/*.ini)
 *   [end]                  Pflicht (fehlt = abgeschnitten)
 * Keine Pfade, Konten oder sonstigen Einstellungen. Import: Datei ist
 * unvertrauenswuerdig (Groesse, Text, Abschnitte, Schluessel, Wertebereiche,
 * Quellen-Zeichensatz streng geprueft; Unbekanntes gezaehlt und ignoriert). */
#define LCX_FORMAT 1
#define LCX_MAX_BYTES (64 * 1024)
#define LCX_SET_MAX 64
enum {
    LCX_OK = 0,
    LCX_E_IO,       /* nicht lesbar */
    LCX_E_TOOBIG,   /* > LCX_MAX_BYTES */
    LCX_E_BINARY,   /* kein Text (NUL/Steuerzeichen) */
    LCX_E_NOTCX,    /* kein [steelbound_controls]-Kopf / kein format */
    LCX_E_NEWER,    /* format > LCX_FORMAT */
    LCX_E_TRUNC,    /* [end] fehlt (abgeschnitten) */
    LCX_E_NAME,     /* Profilname fehlt oder enthaelt einen Pfad */
    LCX_E_VALUE,    /* Wert ausserhalb des Bereichs / ungueltige Quelle */
    LCX_E_LINE      /* Zeile zu lang */
};
typedef struct {
    int format;
    char launcher[32];
    char game[8];     /* "sb" | "loc" */
    char profile[64]; /* Name aus der Datei (geprueft: kein Pfad) */
    int n_set;
    char set[LCX_SET_MAX][96]; /* "key=value", normalisiert und geprueft */
    lctrl_bind_t bind;
    int unknown;      /* ignorierte Abschnitte, Schluessel und Quellen */
} lcx_data_t;         /* gross (~38 KB): nur static/Heap */
/* Schluessel der Liste [settings]: 1 = bekannt + Wert gueltig, 0 = bekannt,
 * Wert ungueltig, -1 = unbekannt. */
int lcx_set_check(const char *key, const char *val);
/* 1 = Wert steht in der Launcher-Oberflaeche (launcher_settings_t), 0 = nur
 * user.cfg [input] (Kalibrierung, Totzonen, Invertierung ...). */
int lcx_set_is_ui(const char *key);
/* Oberflaechenwerte s bzw. user.cfg-Zeilen in d->set uebernehmen (Export). */
void lcx_put_settings(lcx_data_t *d, const launcher_settings_t *s);
int lcx_put_cfg(lcx_data_t *d, const char *user_cfg); /* Anzahl */
/* Oberflaechenwerte aus d nach s (Import). Rueckgabe = Anzahl. */
int lcx_get_settings(const lcx_data_t *d, launcher_settings_t *s);
/* user.cfg-Werte aus d schreiben: Keys ersetzen, joy_calN je Geraet+Achse
 * zusammenfuehren (fremde Geraete bleiben, nichts wird umgehaengt).
 * Rueckgabe 0 = ok (auch: nichts zu tun), 1 = Schreibfehler. */
int lcx_apply_cfg(const lcx_data_t *d, const char *user_cfg);
/* Datei-Text bauen bzw. schreiben (UTF-8, LF). 0 = ok. */
int lcx_build(const lcx_data_t *d, char *out, size_t cap);
int lcx_write_file(const char *path, const lcx_data_t *d);
/* Pruefen + lesen. Rueckgabe LCX_*; err = Spielertext (aktive Sprache).
 * Bei Fehler bleibt d leer (nichts davon darf angewendet werden). */
int lcx_parse(const char *buf, size_t len, lcx_data_t *d, char *err, size_t cap);
int lcx_read_file(const char *path, lcx_data_t *d, char *err, size_t cap);
/* Name fuer das neue Profil: "user_<rest>" (rest aus raw ohne "user_",
 * fremde Zeichen -> '_', max. 40), bei Kollision im Client-Ordner -2, -3 ...
 * 0 = ok, 1 = kein freier Name. */
/* reserved (optional): 1 = Name vergeben, obwohl die Datei fehlt (W894 Nachtrag 1: ein Library-Eintrag nennt ihn) */
int lcx_import_name(const char *client_dir, const char *raw, char *out, size_t cap, int (*reserved)(const char *name));
/* Fehlende Geraete (nur Namen): joyN-Zeilen genutzter Slots ohne Treffer in
 * list (bzw. Slot ohne Zeile und ohne n-tes Geraet), Original-Controller
 * (SBC-Quellen oder sbc_usb=1) ohne sbc_present. Rueckgabe = Anzahl. */
int lcx_missing(const lcx_data_t *d, const ijoy_info_t *list, int n, int sbc_present,
                char out[][96], int max);

/* --- input_selftest --dump pruefen ------------------------------------- */
/* Profil per Client-Tool parsen lassen. 0 = Exit 0 (geparst), Text in out. */
int lctrl_run_dump(const char *client_dir, const char *profile, char *out,
                   size_t cap);

#ifdef __cplusplus
}
#endif
