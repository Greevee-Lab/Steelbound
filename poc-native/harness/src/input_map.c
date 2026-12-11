/* input_map.c - Eingabe-Profile: Quelle -> Controller-Element (W76 CTRL-MAP).
 * Doku: poc-native/docs/EINGABE.md. Harness-unabhaengig (nur C + Win32). */
#include "input_map.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void imap_state_init(imap_state_t *st)
{
    memset(st, 0, sizeof *st);
    st->gear = 8; /* N (7=R, 8=N, 9..13 = 1..5), wie hooks_input.c */
    st->m_ax = 0x7F;
    st->m_ay = 0x7F;
    st->m_step_frame = 0xFFFFFFFFu;
    /* W423 LOC-XSB-LOOP (#71): Client-Aktionen (Menue/Pause, Foto, Feedback, ...) reagieren nur auf eine echte
     * Flanke nach dem Start - eine schon beim Start gehaltene Taste/Achse muss erst losgelassen werden. */
    st->prev_vr_recenter = st->prev_pause = st->prev_feedback_shot = st->prev_feedback_clip = 1;
    st->prev_photo = st->prev_orig_view = st->prev_quick_shot = st->prev_net_hud = st->prev_bot_menu = st->prev_grain_gif = 1;
}

void imap_mouse_center(imap_state_t *st)
{
    st->m_ax = st->m_ay = 0x7F;
    st->m_fx = st->m_fy = 0.0f;
    st->m_sx = st->m_sy = 0; /* W396: Sicht-Akku (mouse_sight=1) mit */
}

static void imap_btn(imap_block_t *s, int idx)
{
    s->buttons[idx / 16] |= (uint16_t)(1u << (idx % 16));
}

/* ---- Maus (1:1 aus hooks_input.c:mouse_apply uebernommen) ----
 * Relativ -> Aiming-/Sight-Akku, Tasten -> bi0/bi1/bi2. Echte Maus nur
 * ohne Replay; synthetische VKs 320-326 sind Replay-Inhalt (BUTTONMAP.md).
 * Polaritaet: rechts/runter = aufwaerts (0xFF/+127), wie Pfeiltasten. */
static void imap_mouse_accu_add_raw(imap_state_t *st,
                                    const imap_snap_t *snap, int dx, int dy)
{
    if (snap->mouse_invert_x) dx = -dx;
    if (snap->mouse_invert_y) dy = -dy;
    if (snap->mouse_sight) {
        st->m_sx += dx;
        st->m_sy += dy;
        if (st->m_sx > 127) st->m_sx = 127;
        if (st->m_sx < -127) st->m_sx = -127;
        if (st->m_sy > 127) st->m_sy = 127;
        if (st->m_sy < -127) st->m_sy = -127;
    } else {
        st->m_ax += dx;
        st->m_ay += dy;
        if (st->m_ax > 0xFF) st->m_ax = 0xFF;
        if (st->m_ax < 0) st->m_ax = 0;
        if (st->m_ay > 0xFF) st->m_ay = 0xFF;
        if (st->m_ay < 0) st->m_ay = 0;
    }
}

/* W87 mouse_abs: Verstaerkung sens/64 Hebelstufen je Maus-Count. Eine
 * Stufe = 0,015 rad = ~9 px auf dem 512-px-Hauptmonitor, Mitte -> Rand
 * ~25 Stufen (W87_rel): sens 4 = 400 Counts, sens 1 = 1600, sens 16 = 100.
 * (Relativ bleibt sens/4 ganzzahlig, bitgenau.) Bei grossen Deltas wird
 * pro Poll weiter auf +-64 Counts begrenzt (wie relativ). */
#define IMAP_ABS_DIV 64.0f

/* W87 mouse_abs: Aiming-Akku feinstufig (Bruchteile bleiben erhalten,
 * langsame Mausbewegungen gehen nicht im /4 verloren). Sight: wie alt. */
static void imap_mouse_accu_add_f(imap_state_t *st, const imap_snap_t *snap,
                                  float dx, float dy)
{
    float vx, vy;
    if (snap->mouse_sight) {
        imap_mouse_accu_add_raw(st, snap,
                                (int)(dx < 0 ? dx - 0.5f : dx + 0.5f),
                                (int)(dy < 0 ? dy - 0.5f : dy + 0.5f));
        return;
    }
    if (snap->mouse_invert_x) dx = -dx;
    if (snap->mouse_invert_y) dy = -dy;
    vx = (float)st->m_ax + st->m_fx + dx;
    vy = (float)st->m_ay + st->m_fy + dy;
    if (vx > 255.0f) vx = 255.0f;
    if (vx < 0.0f) vx = 0.0f;
    if (vy > 255.0f) vy = 255.0f;
    if (vy < 0.0f) vy = 0.0f;
    st->m_ax = (int)(vx + 0.5f);
    st->m_ay = (int)(vy + 0.5f);
    st->m_fx = vx - (float)st->m_ax;
    st->m_fy = vy - (float)st->m_ay;
}

/* W394 LOC-VIEW-PERFRAME: Vorschau des Maus-Akkus ohne Nebenwirkung. Kopie von *st, darauf derselbe Raw-Pfad wie
 * imap_mouse_update (Begrenzung +-64 Counts je Poll, mouse_sens, absolut/relativ) mit den noch nicht abgeholten
 * Deltas dx/dy. *st bleibt unberuehrt; die Simulation liest den Akku weiter genau einmal je Poll. */
void imap_mouse_preview(const imap_state_t *st, const imap_snap_t *snap, int dx, int dy, imap_state_t *out)
{
    int sens = snap->mouse_sens;
    *out = *st;
    if (!snap->mouse_aim || !snap->mouse_raw || snap->real_blocked ||
        (snap->replay_active && !snap->mouse_live))
        return;
    if (sens < 0) sens = 0;
    if (sens > 16) sens = 16;
    if (dx > 64) dx = 64;
    if (dx < -64) dx = -64;
    if (dy > 64) dy = 64;
    if (dy < -64) dy = -64;
    if ((dx || dy) && snap->mouse_abs)
        imap_mouse_accu_add_f(out, snap, (float)(dx * sens) / IMAP_ABS_DIV,
                              (float)(dy * sens) / IMAP_ABS_DIV);
    else if (dx || dy)
        imap_mouse_accu_add_raw(out, snap, dx * sens / 4, dy * sens / 4);
}

static void imap_mouse_update(imap_state_t *st, const imap_snap_t *snap,
                              int *lb, int *rb, int *mb, int *x1, int *x2);
static void imap_stick_rate_step(imap_state_t *st, const imap_profile_t *prof,
                                 const imap_snap_t *snap);
static int imap_axis_centered(imap_axis_t ax, const imap_axis_map_t *m,
                              imap_state_t *st, const imap_snap_t *snap,
                              int full_neg, int full_pos, int *from_mouse);
static void imap_collect_suppression(const imap_profile_t *prof,
                                     imap_snap_t *snap);
static int imap_clampi(int v, int lo, int hi);
static int imap_sight_y_block(int o);

/* W634 LOC-LS-DIRECT (s. input_map.h): naechster Poll der Profil-Abbildung auf Kopien - dieselben Schritte wie
 * imap_profile_apply fuer die vier Achsen (Unterdrueckung, Maus-Akku, relativer Stick, Achsen in derselben Reihenfolge,
 * damit die Pad-Arbitrierung W132 denselben Stand sieht). Maustasten, Kippschalter, Zentrieren (Flanke) bleiben aussen
 * vor; der Akku-Zustand st des Spiels bleibt unberuehrt. */
void imap_profile_axes_preview(const imap_profile_t *prof, const imap_state_t *st,
                               const imap_snap_t *snap, int out[4])
{
    imap_state_t s2 = *st;
    imap_snap_t sn = *snap;
    int lb, rb, mb, x1, x2, o;
    sn.mouse_buttons = 0;
    sn.real_vk = NULL;
    sn.nsupp = 0;
    imap_collect_suppression(prof, &sn);
    imap_mouse_update(&s2, &sn, &lb, &rb, &mb, &x1, &x2);
    sn.frame = snap->frame + 1u; /* naechster Poll: ein Satz des relativen Sticks */
    imap_stick_rate_step(&s2, prof, &sn);
    o = imap_axis_centered(IMAP_AX_AIM_X, &prof->axis[IMAP_AX_AIM_X], &s2, &sn, 127, 128, NULL);
    out[0] = imap_clampi(0x7F + o, 0, 0xFF);
    o = imap_axis_centered(IMAP_AX_AIM_Y, &prof->axis[IMAP_AX_AIM_Y], &s2, &sn, 127, 128, NULL);
    out[1] = imap_clampi(0x7F + o, 0, 0xFF);
    o = imap_axis_centered(IMAP_AX_SIGHT_X, &prof->axis[IMAP_AX_SIGHT_X], &s2, &sn, 127, 127, NULL);
    out[2] = imap_clampi(o, -127, 127);
    o = imap_axis_centered(IMAP_AX_SIGHT_Y, &prof->axis[IMAP_AX_SIGHT_Y], &s2, &sn, 127, 127, NULL);
    out[3] = imap_sight_y_block(o);
}

/* Echte Maustaste: W79 input_source=1 -> snap->real_vk (Fenster-
 * Nachrichten), sonst GetAsyncKeyState (bisher, bitgenau). */
static int imap_real_btn(const imap_snap_t *snap, int vk)
{
    if (snap->real_vk) return snap->real_vk(vk) != 0;
    /* W435: LoC-Testmodus (W341 mouse_live, nur input_test_hook + loc_mouse_test) liest nie die echten Maustasten
     * (sonst wirkten mit mouse_capture=1 und input_source=0 Klicks des Nutzers im unsichtbaren Testclient) */
    if (snap->mouse_live) return 0;
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

/* Akku-Update (muss EINMAL pro Poll laufen, vor der Achsen-Auswertung).
 * Gibt die Maus-Tasten zurueck (L/R/M + W110-Seitentasten X1/X2). */
static void imap_mouse_update(imap_state_t *st, const imap_snap_t *snap,
                              int *lb, int *rb, int *mb, int *x1, int *x2)
{
    *lb = *rb = *mb = *x1 = *x2 = 0;
    if (snap->replay_active && !snap->mouse_live) { /* W341: mouse_live = LoC-Testmodus, echter Pfad */
        if (snap->mouse_aim && snap->frame != st->m_step_frame) {
            int sdx = 0, sdy = 0;
            st->m_step_frame = snap->frame;
            if (snap->key(320, snap->ctx)) sdx += 1;
            if (snap->key(321, snap->ctx)) sdx -= 1;
            if (snap->key(322, snap->ctx)) sdy += 1;
            if (snap->key(323, snap->ctx)) sdy -= 1;
            if (sdx || sdy)
                imap_mouse_accu_add_raw(st, snap, sdx * 4, sdy * 4);
        }
        if (snap->mouse_buttons) {
            if (snap->key(324, snap->ctx)) *lb = 1;
            if (snap->key(325, snap->ctx)) *rb = 1;
            if (snap->key(326, snap->ctx)) *mb = 1;
            if (snap->key(327, snap->ctx)) *x1 = 1; /* W110: X1/X2 */
            if (snap->key(328, snap->ctx)) *x2 = 1;
        }
    } else if (snap->real_blocked) {
        /* W79: kein Fokus / Maus freigegeben -> echte Maus traegt nichts
         * bei; Cursor-Bezug nachfuehren (kein Sprung bei Rueckkehr). */
        POINT pt;
        if (!snap->mouse_raw && GetCursorPos(&pt)) {
            st->m_last_x = (int)pt.x;
            st->m_last_y = (int)pt.y;
            st->m_have_last = 1;
        }
    } else if (snap->mouse_raw) {
        /* W79 mouse_capture: Raw-Input-Deltas (keine Randsaettigung). */
        if (snap->mouse_aim) {
            int sens = snap->mouse_sens;
            int dx = snap->raw_dx, dy = snap->raw_dy;
            if (sens < 0) sens = 0;
            if (sens > 16) sens = 16;
            if (dx > 64) dx = 64;
            if (dx < -64) dx = -64;
            if (dy > 64) dy = 64;
            if (dy < -64) dy = -64;
            if ((dx || dy) && snap->mouse_abs)
                imap_mouse_accu_add_f(st, snap,
                                      (float)(dx * sens) / IMAP_ABS_DIV,
                                      (float)(dy * sens) / IMAP_ABS_DIV);
            else if (dx || dy)
                imap_mouse_accu_add_raw(st, snap, dx * sens / 4,
                                        dy * sens / 4);
        }
        if (snap->mouse_buttons) {
            if (imap_real_btn(snap, VK_LBUTTON)) *lb = 1;
            if (imap_real_btn(snap, VK_RBUTTON)) *rb = 1;
            if (imap_real_btn(snap, VK_MBUTTON)) *mb = 1;
            if (imap_real_btn(snap, VK_XBUTTON1)) *x1 = 1;
            if (imap_real_btn(snap, VK_XBUTTON2)) *x2 = 1;
        }
    } else {
        if (snap->mouse_aim) {
            POINT pt;
            if (GetCursorPos(&pt)) {
                if (st->m_have_last) {
                    int sens = snap->mouse_sens;
                    int dx = (int)pt.x - st->m_last_x;
                    int dy = (int)pt.y - st->m_last_y;
                    if (sens < 0) sens = 0;
                    if (sens > 16) sens = 16;
                    if (dx > 64) dx = 64;
                    if (dx < -64) dx = -64;
                    if (dy > 64) dy = 64;
                    if (dy < -64) dy = -64;
                    if ((dx || dy) && snap->mouse_abs)
                        imap_mouse_accu_add_f(st, snap,
                                              (float)(dx * sens) / IMAP_ABS_DIV,
                                              (float)(dy * sens) / IMAP_ABS_DIV);
                    else if (dx || dy)
                        imap_mouse_accu_add_raw(st, snap, dx * sens / 4,
                                                dy * sens / 4);
                }
                st->m_last_x = (int)pt.x;
                st->m_last_y = (int)pt.y;
                st->m_have_last = 1;
            }
        }
        if (snap->mouse_buttons) {
            if (imap_real_btn(snap, VK_LBUTTON)) *lb = 1;
            if (imap_real_btn(snap, VK_RBUTTON)) *rb = 1;
            if (imap_real_btn(snap, VK_MBUTTON)) *mb = 1;
            if (imap_real_btn(snap, VK_XBUTTON1)) *x1 = 1;
            if (imap_real_btn(snap, VK_XBUTTON2)) *x2 = 1;
        }
    }
}

/* W79 INPUT-REAL: Kippschalter bi34..bi38 als Rastschalter (s. Header). */
unsigned imap_toggles_apply(imap_block_t *blk, imap_state_t *st,
                            const imap_snap_t *snap)
{
    unsigned changed = 0;
    int i;
    st->tog_lvlchg = 0;
    for (i = 0; i < 5; i++) {
        int bi = 34 + i;
        uint16_t bit = (uint16_t)(1u << (bi % 16));
        int sig = (blk->buttons[bi / 16] & bit) != 0;
        if (snap->tog_ext && (snap->tog_hasdev & (1u << i))) {
            /* W552 (GitHub #127): Geraete-Anteil aus tog_dev (gehalten, solange blind), Rest aus tog_oth. */
            uint8_t m = (uint8_t)(1u << i);
            int dev = (snap->tog_dev & m) != 0;
            int key = snap->key('1' + i, snap->ctx) != 0 || (snap->tog_oth & m) != 0;
            blk->buttons[bi / 16] &= (uint16_t)~bit;
            if (snap->tog_state & m) { /* Schalter (Zustand): Tasten klappen um, Geraete-Zustand setzt */
                if (key && !(st->tog_prev & m)) {
                    st->tog_latch ^= m;
                    changed |= m;
                }
                if (dev != ((st->tog_dprev & m) != 0) && dev != ((st->tog_latch & m) != 0)) {
                    st->tog_latch ^= m;
                    changed ^= m; /* Taste und Geraet im selben Poll: Ergebnis zaehlt */
                    st->tog_lvlchg |= m;
                }
                sig = key;
            } else {
                sig = key || dev;
            }
            if (dev) st->tog_dprev |= m;
            else st->tog_dprev &= (uint8_t)~m;
            if (sig && !(st->tog_prev & m) && !(snap->tog_state & m)) {
                st->tog_latch ^= m;
                changed |= m;
            }
            if (sig) st->tog_prev |= m;
            else st->tog_prev &= (uint8_t)~m;
            if (st->tog_latch & m) blk->buttons[bi / 16] |= bit;
            continue;
        }
        if (snap->key('1' + i, snap->ctx)) sig = 1;
        blk->buttons[bi / 16] &= (uint16_t)~bit;
        if (sig && !(st->tog_prev & (1u << i))) {
            st->tog_latch ^= (uint8_t)(1u << i);
            changed |= 1u << i;
        }
        if (sig) st->tog_prev |= (uint8_t)(1u << i);
        else st->tog_prev &= (uint8_t)~(1u << i);
        if (st->tog_latch & (1u << i)) blk->buttons[bi / 16] |= bit;
    }
    return changed;
}

/* W451 LOC-TOGGLE-SYNC (s. Header). */
unsigned imap_loctog_step(imap_loctog_t *t, const imap_loctog_view_t *v, uint8_t *latch, unsigned chg,
                          uint16_t *btn2)
{
    unsigned refl = 0;
    int i, armed = v && v->valid && v->phase == 1 && v->sub == 1;
    for (i = 0; i < 5; i++) {
        uint8_t bit = (uint8_t)(1u << i);
        uint16_t bb = (uint16_t)(1u << (2 + i));
        if ((chg & bit) && armed && v->st[i] == 4 && !(*latch & bit)) {
            *latch |= bit; /* bleibt eingerastet */
            if (!(t->pulse & bit)) t->n[i] = 0;
            t->pulse |= bit;
            refl |= bit;
        }
        if (t->pulse & bit) {
            int done;
            if (t->n[i] < 255u) t->n[i]++;
            done = !(*latch & bit) || t->n[i] > IMAP_LOCTOG_MAX ||
                   (t->n[i] > IMAP_LOCTOG_MIN && !(armed && v->st[i] == 4));
            if (done) {
                t->pulse &= (uint8_t)~bit;
                t->n[i] = 0;
                if (*latch & bit) *btn2 |= bb;
            } else {
                *btn2 &= (uint16_t)~bb;
            }
        }
    }
    return refl;
}

/* ---- W380 LOC-DODGE: Ausweich-Hilfe ----
 * Original (LoC und SB, gleiche VT-Logik; LOC_BOOT "W380"): die Pedal-Flanke startet den Seitenschritt, die
 * Richtung liest das Spiel erst einen Tick spaeter aus dem Drehhebel, und das Loslassen des Pedals beendet den
 * Schritt sofort. Ein Tastentipp (1-2 Ticks) gibt daher nur Anlauf und Ton ohne Strecke, ein Tipp mit A/D im
 * selben Tick einen Schritt geradeaus. Am Original-Controller tritt man das Pedal und haelt den Drehhebel.
 * Die Hilfe macht aus dem digitalen Tipp einen kurzen Pedaltritt: Pedal links und die Richtung des Drucks
 * bleiben hold Polls stehen. Kein Eingriff ins Spiel; die Werte laufen ueber den Eingabesatz (Netzspiel
 * synchron). */
void imap_slide_assist(imap_state_t *st, imap_block_t *blk, int dig, int hold)
{
    int r = blk->rot_lever > 25 ? 1 : (blk->rot_lever < -25 ? -1 : 0); /* Totzone des Spiels (|x| < 25,6) */
    if (hold <= 0) {
        st->sa_prev = (uint8_t)(dig != 0);
        st->sa_hold = 0;
        return;
    }
    if (hold > 255) hold = 255;
    if (r) {
        st->sa_last = (int8_t)r;
        st->sa_age = 0;
    } else if (st->sa_age < 255) {
        st->sa_age++;
    }
    if (dig && !st->sa_prev) { /* Druck: Fenster starten, Richtung aus diesem oder den 2 Vor-Polls */
        st->sa_hold = (uint8_t)hold;
        st->sa_dir = st->sa_age <= 2 ? st->sa_last : 0;
    }
    st->sa_prev = (uint8_t)(dig != 0);
    if (st->sa_hold) {
        st->sa_hold--;
        if (r) st->sa_dir = (int8_t)r; /* neueste Richtung im Fenster gewinnt */
        blk->pedal_l = 0xFF;
        if (!r && st->sa_dir) blk->rot_lever = (int8_t)(st->sa_dir * 127);
    }
}

/* ---- Profil-Auswertung ---- */

/* W221 HOTAS: JOY-Atom (Code s. IMAP_JOY_CODE). POV: jede Richtung deckt
 * +-67,5 Grad ab (Diagonalen loesen beide Nachbarn aus). Zone: Stellung in
 * Prozent des Wegs (0 = Minimum), lo <= p < hi (hi = 100 einschliesslich). */
static int imap_joy_atom_active(int code, const imap_snap_t *snap)
{
    int slot = IMAP_JOY_SLOT(code), idx = IMAP_JOY_IDX(code);
    const imap_joy_state_t *js;
    if (!(snap->joy_mask & (1u << slot))) return 0;
    js = &snap->joy[slot];
    switch (IMAP_JOY_TYP(code)) {
    case 0:
        if (idx >= IJOY_BTNS) return 0;
        return (js->btn[idx >> 5] >> (idx & 31)) & 1u;
    case 1: {
        int pv = (idx >> 2) < IJOY_POVS ? js->pov[idx >> 2] : -1;
        int c = (idx & 3) * 9000, d;
        if (pv < 0) return 0;
        d = pv - c;
        if (d < 0) d = -d;
        if (d > 18000) d = 36000 - d;
        return d <= 6750;
    }
    case 2: {
        float p;
        int lo = IMAP_JOY_LO(code), hi = IMAP_JOY_HI(code);
        if (idx >= IJOY_AXES) return 0;
        p = ((float)js->axis[idx] + 32768.0f) * 100.0f / 65535.0f;
        if (code & IMAP_JOY_INVF) p = 100.0f - p; /* W226: inv=1 */
        return p >= (float)lo && (p < (float)hi || (hi >= 100 && p <= 100.0f));
    }
    }
    return 0;
}

/* ---- W260 MOUSE-WHEEL: Rasten -> Tastenimpulse (s. input_map.h) ---- */
#define IMAP_WHEEL_DELTA 120 /* WHEEL_DELTA: eine Raste */
void imap_wheel_add(imap_wheel_t *w, int horiz, int delta)
{
    long acc;
    int pos = horiz ? IMAP_WHEEL_RIGHT : IMAP_WHEEL_UP;
    int neg = horiz ? IMAP_WHEEL_LEFT : IMAP_WHEEL_DOWN;
    horiz = horiz ? 1 : 0;
    if (!w || !delta) return;
    acc = w->acc[horiz];
    if ((acc > 0 && delta < 0) || (acc < 0 && delta > 0))
        acc = 0; /* Richtungswechsel: Rest der anderen Richtung verwerfen */
    acc += delta;
    while (acc >= IMAP_WHEEL_DELTA || acc <= -IMAP_WHEEL_DELTA) {
        int d = acc > 0 ? pos : neg;
        acc += acc > 0 ? -IMAP_WHEEL_DELTA : IMAP_WHEEL_DELTA;
        if (InterlockedIncrement(&w->pend[d]) > IMAP_WHEEL_MAXQ)
            InterlockedDecrement(&w->pend[d]);
        if (InterlockedIncrement(&w->cnt[d]) > IMAP_WHEEL_MAXQ) /* W384 */
            InterlockedDecrement(&w->cnt[d]);
    }
    InterlockedExchange(&w->acc[horiz], acc);
}

void imap_wheel_clear(imap_wheel_t *w)
{
    int i;
    if (!w) return;
    InterlockedExchange(&w->acc[0], 0);
    InterlockedExchange(&w->acc[1], 0);
    for (i = 0; i < IMAP_WHEEL_N; i++) {
        InterlockedExchange(&w->pend[i], 0);
        InterlockedExchange(&w->cnt[i], 0); /* W384 */
    }
}

unsigned imap_wheel_step(imap_wheel_t *w, unsigned frame, int blocked)
{
    unsigned m = 0;
    int i, newf;
    if (!w) return 0;
    newf = !w->stepv || frame != w->stepf; /* W384: Zaehler nur im ersten Poll je Frame */
    w->stepv = 1;
    w->stepf = frame;
    w->steps = 0;
    for (i = 0; i < IMAP_WHEEL_N; i++) {
        if (blocked) { /* gesperrt: nichts anstauen, laufenden Impuls beenden */
            InterlockedExchange(&w->pend[i], 0);
            InterlockedExchange(&w->cnt[i], 0); /* W384 */
            w->on[i] = 0;
            continue;
        }
        while (newf) { /* W384 (GH #63): eine Raste je Frame fuer Tuner/Gang */
            long c = w->cnt[i];
            if (c <= 0) break;
            if (InterlockedCompareExchange(&w->cnt[i], c - 1, c) == c) {
                w->steps |= 1u << i;
                break;
            }
        }
        if (w->on[i]) {
            unsigned d = frame - w->f0[i];
            if (d < IMAP_WHEEL_ON) { m |= 1u << i; continue; }
            if (d < IMAP_WHEEL_ON + IMAP_WHEEL_OFF) continue;
            w->on[i] = 0;
        }
        for (;;) { /* naechste Raste uebernehmen (UI-Thread zaehlt parallel) */
            long p = w->pend[i];
            if (p <= 0) break;
            if (InterlockedCompareExchange(&w->pend[i], p - 1, p) == p) {
                w->on[i] = 1;
                w->f0[i] = frame;
                m |= 1u << i;
                break;
            }
        }
    }
    return m;
}

unsigned imap_wheel_steps(const imap_wheel_t *w)
{
    return w ? w->steps : 0u;
}

static int imap_atom_active(const imap_atom_t *a, const imap_snap_t *snap)
{
    switch (a->kind) {
    case IMAP_A_KEY:
        return snap->key(a->code, snap->ctx) != 0;
    case IMAP_A_MOUSEBTN:
        if (!snap->mouse_buttons) return 0;
        if (snap->replay_active && !snap->mouse_live) /* W341 */
            return snap->key(324 + a->code, snap->ctx) != 0;
        if (snap->real_blocked) return 0; /* W79: kein Fokus/freigegeben */
        if (a->code >= IMAP_WHEEL_CODE0) /* W260: Mausrad-Impuls */
            return (snap->wheel_mask >> (a->code - IMAP_WHEEL_CODE0)) & 1u;
        {
            int vk = a->code == 0 ? VK_LBUTTON :
                     a->code == 1 ? VK_RBUTTON :
                     a->code == 2 ? VK_MBUTTON :
                     a->code == 3 ? VK_XBUTTON1 : VK_XBUTTON2;
            return imap_real_btn(snap, vk);
        }
    case IMAP_A_PADBTN:
    case IMAP_A_PADDPAD:
        if (!snap->pad_present) return 0;
        return (snap->pad.buttons & (uint16_t)a->code) != 0;
    case IMAP_A_PADTRIG:
        if (!snap->pad_present) return 0;
        return (a->code == 0 ? snap->pad.lt : snap->pad.rt) > 127;
    case IMAP_A_SBC: /* W159: Original-Controller-Taste bi0..38 */
        if (!snap->sbc_present) return 0;
        if (a->code < 0 || a->code >= 39) return 0;
        return ((snap->sbc[a->code / 16] >> (a->code % 16)) & 1u) != 0;
    case IMAP_A_JOY: /* W221 HOTAS: Taste / POV-Richtung / Achsen-Zone */
        return imap_joy_atom_active(a->code, snap);
    }
    return 0;
}

static int imap_chord_has_back(const imap_chord_t *c)
{
    if ((c->a.kind == IMAP_A_PADBTN && c->a.code == IMAP_PAD_BACK) ||
        (c->chord && c->b.kind == IMAP_A_PADBTN &&
         c->b.code == IMAP_PAD_BACK))
        return 1;
    return 0;
}

static int imap_chord_uses_pad(const imap_chord_t *c)
{
    if (c->a.kind == IMAP_A_PADBTN || c->a.kind == IMAP_A_PADDPAD ||
        c->a.kind == IMAP_A_PADTRIG)
        return 1;
    if (c->chord && (c->b.kind == IMAP_A_PADBTN ||
                     c->b.kind == IMAP_A_PADDPAD ||
                     c->b.kind == IMAP_A_PADTRIG))
        return 1;
    return 0;
}

/* Eine Alternative ist aktiv, wenn Atome (+ Akkord-Partner) aktiv sind und
 * die SHIFT-Bedingung gilt. Shift-Ebene: ist BACK gehalten, gelten nur
 * Pad-Alternativen mit BACK (Basis-Funktionen schweigen, z. B. feuert
 * BACK+RB als Gang-hebung nicht die Hauptwaffe). Tastatur/Maus unbeeinflusst,
 * Achsen (Sticks/Trigger) bleiben live. */
static int imap_chord_active(const imap_chord_t *c, const imap_snap_t *snap,
                             int ignore_cond, int only_nonvirtual)
{
    int back_held, i;
    if (!imap_atom_active(&c->a, snap)) return 0;
    if (c->chord && !imap_atom_active(&c->b, snap)) return 0;
    if (!c->chord) {
        /* Basis-Bindung schweigt, wenn ihr Atom in einem aktiven Akkord
         * steckt (Akkord gewinnt, kein Doppelfeuer). */
        for (i = 0; i < snap->nsupp; i++) {
            if (snap->supp[i].kind == (int)c->a.kind &&
                snap->supp[i].code == c->a.code)
                return 0;
        }
    }
    if (only_nonvirtual) {
        if (c->a.kind == IMAP_A_KEY && c->a.code >= 256) return 0;
        if (c->chord && c->b.kind == IMAP_A_KEY && c->b.code >= 256)
            return 0;
    }
    back_held = snap->pad_present &&
                (snap->pad.buttons & IMAP_PAD_BACK) != 0;
    if (back_held && imap_chord_uses_pad(c) && !imap_chord_has_back(c))
        return 0;
    if (!ignore_cond && c->cond) {
        int sh = snap->key(VK_SHIFT, snap->ctx) != 0;
        if (c->cond == 1 && !sh) return 0;
        if (c->cond == 2 && sh) return 0;
    }
    return 1;
}

static int imap_bind_active(const imap_bind_t *b, const imap_snap_t *snap)
{
    int i;
    for (i = 0; i < b->n; i++) {
        if (imap_chord_active(&b->alt[i], snap, 0, 0)) return 1;
    }
    return 0;
}

/* W299 REPLAY: wie imap_bind_active, aber Alternativen mit Maustaste zaehlen nicht. */
static int imap_bind_active_nomouse(const imap_bind_t *b, const imap_snap_t *snap)
{
    int i;
    for (i = 0; i < b->n; i++) {
        const imap_chord_t *c = &b->alt[i];
        if (c->a.kind == IMAP_A_MOUSEBTN || (c->chord && c->b.kind == IMAP_A_MOUSEBTN)) continue;
        if (imap_chord_active(c, snap, 0, 0)) return 1;
    }
    return 0;
}

/* Binde-Druck ohne SHIFT-Bedingung (Maus-Unterdrueckung wie bisher: Pfeile
 * schlagen die Maus auch MIT Shift, s. mouse_apply arrow_x). */
static int imap_bind_active_raw(const imap_bind_t *b, const imap_snap_t *snap)
{
    int i;
    for (i = 0; i < b->n; i++) {
        if (imap_chord_active(&b->alt[i], snap, 1, 0)) return 1;
    }
    return 0;
}

/* W546 (GitHub #124) GEAR-ZONES: Hysterese fuer den Gang aus Achsen-Zonen (Profilzeile gear.hyst = h, Prozent des
 * Wegs). Der zuletzt per Zone gewaehlte Gang bleibt, solange die Achse in seiner um h erweiterten Zone steht; so
 * flackert der Gang an einer Grenze nicht. Erweitert werden nur einfache Zonen-Alternativen (JOY-Achsenzone ohne
 * Akkord/Shift-Bedingung), alle anderen zaehlen wie in imap_bind_active. */
static int imap_bind_active_hyst(const imap_bind_t *b, const imap_snap_t *snap, int h)
{
    int i;
    if (imap_bind_active(b, snap)) return 1;
    for (i = 0; i < b->n; i++) {
        const imap_chord_t *c = &b->alt[i];
        int code = c->a.code, lo, hi;
        if (c->chord || c->cond || c->a.kind != IMAP_A_JOY || IMAP_JOY_TYP(code) != 2) continue;
        lo = IMAP_JOY_LO(code) - h;
        hi = IMAP_JOY_HI(code) + h;
        if (lo < 0) lo = 0;
        if (hi > 100) hi = 100;
        code = (code & ~((0x7F << 7) | 0x7F)) | (lo << 7) | hi;
        if (imap_joy_atom_active(code, snap)) return 1;
    }
    return 0;
}

/* NORM: Stick -32768..32767 -> -1..1 (XInput, + = rechts/oben). */
static float imap_stick_norm(int16_t v)
{
    float f = v >= 0 ? (float)v / 32767.0f : (float)v / 32768.0f;
    if (f > 1.0f) f = 1.0f;
    if (f < -1.0f) f = -1.0f;
    return f;
}

/* W221 HOTAS: Quelle traegt bei (Pad da bzw. JOY-Slot hat ein Geraet). */
static int imap_src_live(int src, const imap_snap_t *snap)
{
    if (src < 0) return 0;
    if (src < IMAP_SRC_JOY) return snap->pad_present;
    return (int)((snap->joy_mask >> (((src - IMAP_SRC_JOY) >> 3) & 3)) & 1u);
}

/* Zentrierte Analogquelle: Pad-Stick (0..3) oder JOY-Achse. */
static int imap_src_centered(int src)
{
    return (src >= 0 && src <= 3) || src >= IMAP_SRC_JOY;
}

/* W271 STICK-RELATIVE: Quelle wirkt relativ (Geschwindigkeit) - nur
 * zentrierte Quellen auf aim_x/aim_y; ":mode=" vor globalem stick_aim. */
static int imap_src_rate(imap_axis_t ax, const imap_analog_t *a,
                         const imap_snap_t *snap)
{
    if (ax != IMAP_AX_AIM_X && ax != IMAP_AX_AIM_Y) return 0;
    if (!imap_src_centered(a->src)) return 0;
    if (a->amode == IMAP_AMODE_RATE) return 1;
    if (a->amode == IMAP_AMODE_POSITION) return 0;
    return snap->stick_aim != 0;
}

/* W221 HOTAS: JOY-Achse -> zentriert -1..1 (pedal = 0) bzw. Pedal 0..1
 * (pedal = 1: voller Weg Minimum -> 0, Maximum -> 1; half = nur positive
 * Haelfte). Reihenfolge: Invertierung, Totzone (reskaliert; Pedal: am
 * Ruhe-Ende), Kurve, Empfindlichkeit (geklemmt). Keine globale Pad-Totzone. */
static float imap_joy_value(const imap_analog_t *a, const imap_snap_t *snap,
                            int pedal)
{
    int slot = ((a->src - IMAP_SRC_JOY) >> 3) & 3;
    int ax = (a->src - IMAP_SRC_JOY) & 7;
    float v, s, m;
    if (!(snap->joy_mask & (1u << slot))) return 0.0f;
    v = imap_stick_norm(snap->joy[slot].axis[ax]);
    if (a->inv) v = -v;
    if (pedal) {
        if (a->half) m = v < 0 ? 0.0f : v;
        else m = (v + 1.0f) * 0.5f;
        s = 1.0f;
    } else {
        s = v < 0 ? -1.0f : 1.0f;
        m = v < 0 ? -v : v;
    }
    if (m < a->dz) return 0.0f;
    if (a->dz > 0.0f) m = (m - a->dz) / (1.0f - a->dz);
    if (a->curve != 1.0f && a->curve > 0.0f) m = powf(m, a->curve);
    if (a->sens > 0.0f && a->sens != 1.0f) m *= a->sens;
    if (m > 1.0f) m = 1.0f;
    return s * m;
}

/* Analogquelle -> -1..1 (Trigger: 0..1) mit Invertierung, Totzone
 * (reskaliert) und Kurve. */
static float imap_analog_value(const imap_analog_t *a,
                               const imap_snap_t *snap)
{
    float v;
    if (a->src >= IMAP_SRC_JOY) return imap_joy_value(a, snap, 0);
    if (a->src < 0 || !snap->pad_present) return 0.0f;
    switch (a->src) {
    case 0: v = imap_stick_norm(snap->pad.lx); break;
    case 1: v = imap_stick_norm(snap->pad.ly); break;
    case 2: v = imap_stick_norm(snap->pad.rx); break;
    case 3: v = imap_stick_norm(snap->pad.ry); break;
    case 4: v = (float)snap->pad.lt / 255.0f; break;
    case 5: v = (float)snap->pad.rt / 255.0f; break;
    default: return 0.0f;
    }
    if (a->inv) v = -v;
    /* W143: globale Totzone als Untergrenze (max mit Profilwert). */
    {
        float fl = a->src <= 3 ? snap->pad_dz_stick : snap->pad_dz_trig;
        float dz = a->dz < fl ? fl : a->dz;
        if (a->src <= 3) {
            float av = v < 0 ? -v : v;
            if (av < dz) return 0.0f;
            v = (v < 0 ? -1.0f : 1.0f) * (av - dz) / (1.0f - dz);
            if (a->curve != 1.0f && a->curve > 0.0f) {
                float s = v < 0 ? -1.0f : 1.0f;
                float m = v < 0 ? -v : v;
                v = s * powf(m, a->curve);
            }
        } else {
            /* Trigger einseitig: Totzone schneidet nur ab. */
            if (v < dz) return 0.0f;
        }
    }
    return v;
}

/* Maus-Kandidat einer Achse in Ziel-Einheiten (muss idle 0 liefern).
 * Rueckgabe 1 = Maus traegt bei (Gatter + Modus ok). */
static int imap_mouse_candidate(imap_axis_t ax, const imap_axis_map_t *m,
                                imap_state_t *st, const imap_snap_t *snap,
                                int *out)
{
    if (!snap->mouse_aim || !m->mouse) return 0;
    if (m->mouse_sight >= 0 && m->mouse_sight != snap->mouse_sight)
        return 0;
    switch (ax) {
    case IMAP_AX_AIM_X:
        if (snap->mouse_sight || m->mouse != 1) return 0;
        *out = st->m_ax - 0x7F;
        return 1;
    case IMAP_AX_AIM_Y:
        if (snap->mouse_sight || m->mouse != 2) return 0;
        *out = st->m_ay - 0x7F;
        return 1;
    case IMAP_AX_SIGHT_X:
        if (!snap->mouse_sight || m->mouse != 1) return 0;
        *out = st->m_sx;
        return 1;
    case IMAP_AX_SIGHT_Y:
        if (!snap->mouse_sight || m->mouse != 2) return 0;
        *out = st->m_sy;
        return 1;
    default:
        return 0;
    }
}

static int imap_clampi(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* W754 VIEWY-CENTER: Profil-Offset o von Sicht Y (0 = Ruhe) -> Block-Wert. Das Spiel liest ~Wert, also -o
 * (input_map.h IMAP_SIGHT_Y_REST): Ruhe 0 fuer jede Eingabeart, Vollausschlag +-127 symmetrisch (Block -128..126). */
static int imap_sight_y_block(int o)
{
    return imap_clampi(o, -127, 127) + IMAP_SIGHT_Y_REST;
}

/* W132 PAD-ARB: einachsige Arbitrierung Pad gegen Maus - exakt die
 * Zustandstabelle von imap_arb_axes (W128, "zuletzt aktives Geraet
 * gewinnt"), einachsig, in Offset-Einheiten (0 = neutral). mouse =
 * Maus-Kandidat, pad = Pad-Kandidat, mpos = Mausstellung in Hebelstufen
 * (fuer die Wake-Schwelle). dead: Pad-Bewegung > dead holt die Achse;
 * wake: Mausbewegung >= wake bei ruhendem Pad holt sie zurueck. */
int imap_arb_pad1(imap_arb1_t *a, int mouse, int pad, float mpos,
                  int dead, float wake, int *wism)
{
    float dm;
    if (!a) {
        if (wism) *wism = 1;
        return mouse;
    }
    if (!a->init) {
        a->owns = 0;
        a->ref = pad;
        a->last = pad;
        a->m_last = mpos;
        a->m_move = 0.0f;
        a->init = 1;
    }
    dm = (float)fabs((double)mpos - (double)a->m_last);
    a->m_last = mpos;
    if (!a->owns) {
        if (abs(pad - a->ref) > dead) {
            a->owns = 1;
            a->last = pad;
            a->m_move = 0.0f;
        }
    } else {
        if (abs(pad - a->last) > dead) {
            a->last = pad; /* Pad aktiv: Maus-Zittern zaehlt nicht */
            a->m_move = 0.0f;
        } else {
            a->m_move += dm;
            if (a->m_move >= wake) {
                a->owns = 0;
                a->ref = pad;
                a->m_move = 0.0f;
            }
        }
    }
    if (wism) *wism = !a->owns;
    return a->owns ? pad : mouse;
}

/* W271: Achse hat in diesem Poll eine relative Quelle mit Geraet. */
static int imap_axis_rate_on(imap_axis_t ax, const imap_state_t *st)
{
    if (ax == IMAP_AX_AIM_X) return (st->m_rate_src & 1u) != 0;
    if (ax == IMAP_AX_AIM_Y) return (st->m_rate_src & 2u) != 0;
    return 0;
}

/* W271 STICK-RELATIVE: relative Quellen (Pad-Stick/JOY-Achse auf aim_x/
 * aim_y, s. imap_src_rate) einmal je Spiel-Frame integrieren: Auslenkung
 * (Totzone >= IMAP_STICK_RATE_DZ, Kurve, Invertierung wie immer) * Rate
 * (* Beschleunigung) -> auf den virtuellen Hebel m_ax+m_fx bzw. m_ay+m_fy
 * (derselbe wie die Maus: beide addieren, kein Sprung beim Geraetewechsel),
 * geklemmt 0..255. Loslassen = Stellung bleibt. Setzt m_rate_src. */
static void imap_stick_rate_step(imap_state_t *st, const imap_profile_t *prof,
                                 const imap_snap_t *snap)
{
    unsigned dt;
    int k;
    float rate = snap->stick_aim_rate > 0.0f ? snap->stick_aim_rate
                                             : 4.0f * IMAP_STICK_RATE_PER_SENS;
    st->m_rate_src = 0;
    st->m_rate_move = 0;
    if (!st->s_have) dt = 1u;
    else if (snap->frame == st->s_frame) dt = 0u;
    else {
        dt = snap->frame - st->s_frame;
        if (dt > 4u) dt = 4u; /* Pause/Stall: kein Satz */
    }
    for (k = 0; k < 2; k++) {
        imap_axis_t ax = k ? IMAP_AX_AIM_Y : IMAP_AX_AIM_X;
        const imap_axis_map_t *m = &prof->axis[ax];
        float rv = 0.0f;
        int i, has = 0;
        for (i = 0; i < 2; i++) {
            imap_analog_t a = m->pad[i];
            float v;
            if (!imap_src_rate(ax, &a, snap) || !imap_src_live(a.src, snap))
                continue;
            has = 1;
            if (a.dz < IMAP_STICK_RATE_DZ) a.dz = IMAP_STICK_RATE_DZ;
            v = imap_analog_value(&a, snap);
            if ((v < 0 ? -v : v) > (rv < 0 ? -rv : rv)) rv = v;
        }
        if (!has) {
            st->s_hold[k] = 0;
            continue;
        }
        st->m_rate_src |= (uint8_t)(1u << k);
        if (!dt) continue;
        if ((rv < 0 ? -rv : rv) >= 0.95f) st->s_hold[k] += (int)dt;
        else st->s_hold[k] = 0;
        if (rv != 0.0f) {
            float mult = 1.0f, d, vv, *fp;
            int *ip;
            if (snap->stick_aim_accel > 0) {
                float r = (float)(st->s_hold[k] - 6) / 15.0f;
                if (r < 0.0f) r = 0.0f;
                if (r > 1.0f) r = 1.0f;
                mult += 0.5f * (float)snap->stick_aim_accel * r;
            }
            d = rv * rate * mult * (float)dt;
            ip = k ? &st->m_ay : &st->m_ax;
            fp = k ? &st->m_fy : &st->m_fx;
            vv = (float)*ip + *fp + d;
            if (vv > 255.0f) vv = 255.0f;
            if (vv < 0.0f) vv = 0.0f;
            *ip = (int)(vv + 0.5f);
            *fp = vv - (float)*ip;
            st->m_rate_move |= (uint8_t)(1u << k);
        }
    }
    if (dt) {
        st->s_frame = snap->frame;
        st->s_have = 1;
    }
}

/* Zentrierte Achse (Aiming/Rotation/Sight): digital voll, Maus-Akku,
 * Pad-Analog; groesste Auslenkung gewinnt (Gleichstand: digital > Maus
 * > Pad). raw_dig unterdrueckt die Maus auch bei verfehlter SHIFT-
 * Bedingung (keyboard_default: Pfeile + Shift lassen Aiming unberuehrt).
 * W132 (pad_axis_arb=1): Hat die Achse Pad-Quellen, ist ein Pad da und
 * liefert die Maus, entscheiden Pad gegen Maus per "zuletzt aktives
 * Geraet gewinnt" (imap_arb_pad1); Digitalachsen bleiben wie bisher. */
static int imap_axis_centered(imap_axis_t ax, const imap_axis_map_t *m,
                              imap_state_t *st, const imap_snap_t *snap,
                              int full_neg, int full_pos, int *from_mouse)
{
    int best = 0, have = 0, i, mc = 0, moff, mvalid = 0, mwon = 0;
    int neg_p = imap_bind_active(&m->neg, snap);
    int pos_p = imap_bind_active(&m->pos, snap);
    int raw = imap_bind_active_raw(&m->neg, snap) ||
              imap_bind_active_raw(&m->pos, snap);
    int dhave = 0;   /* W132: Digitalauslenkung liegt an */
    int mcon = 0;    /* W132: Maus liefert auf dieser Achse */
    int po = 0;      /* W132: beste Pad-Auslenkung (0 = keine) */
    int pbound = 0;  /* W132: Achse hat Pad-Quellen */
    int plive = 0;   /* W221: davon mindestens eine mit Geraet (Pad/JOY) */
    if (neg_p) {
        best = -full_neg;
        have = dhave = 1;
    } else if (pos_p) {
        best = full_pos;
        have = dhave = 1;
    }
    if (!raw && imap_mouse_candidate(ax, m, st, snap, &mc)) {
        mcon = 1;
        mvalid = !have; /* W87: Maus ist Quelle, auch wenn der Akku mittig steht */
        if (mc != 0) {
            moff = mc < 0 ? -mc : mc;
            if (!have || moff > (best < 0 ? -best : best)) {
                best = mc;
                have = 1;
                mwon = 1;
            }
        }
    }
    if (!mcon && imap_axis_rate_on(ax, st)) {
        /* W271: relativer Stick ohne Maus-Kandidat (Maus aus, Maus auf der
         * Sicht, Achse ohne MOUSE-Quelle): der virtuelle Hebel ist Quelle
         * wie die Maus (haelt die Stellung, auch bei Pfeil+SHIFT). */
        mc = (ax == IMAP_AX_AIM_X ? st->m_ax : st->m_ay) - 0x7F;
        mcon = 1;
        mvalid = !have;
        if (mc != 0) {
            moff = mc < 0 ? -mc : mc;
            if (!have || moff > (best < 0 ? -best : best)) {
                best = mc;
                have = 1;
                mwon = 1;
            }
        }
    }
    for (i = 0; i < 2; i++) {
        if (imap_src_centered(m->pad[i].src) &&
            !imap_src_rate(ax, &m->pad[i], snap)) { /* W271: nur Position */
            pbound = 1;
            if (imap_src_live(m->pad[i].src, snap)) plive = 1;
        }
    }
    if (plive) { /* W221: Pad- oder JOY-Quelle mit Geraet */
        for (i = 0; i < 2; i++) {
            if (!imap_src_centered(m->pad[i].src) ||
                !imap_src_live(m->pad[i].src, snap) ||
                imap_src_rate(ax, &m->pad[i], snap))
                continue;
            {
                float v = imap_analog_value(&m->pad[i], snap);
                int o = v >= 0 ? (int)(v * (float)full_pos + 0.5f)
                               : (int)(v * (float)full_neg - 0.5f);
                int ao = o < 0 ? -o : o;
                int ab = po < 0 ? -po : po;
                if (o != 0 && ao > ab) {
                    po = o;
                }
            }
        }
    }
    if (snap->pad_axis_arb && pbound && plive && mcon) {
        /* W132: Pad gegen Maus per Arbitrierung statt Max-Abs. */
        int slot, w, wism = 0, wb, bb;
        if (ax == IMAP_AX_AIM_X) slot = 0;
        else if (ax == IMAP_AX_AIM_Y) slot = 1;
        else if (ax == IMAP_AX_SIGHT_X) slot = 2;
        else slot = 3; /* mcon => nur diese 4 Achsen (s. imap_mouse_candidate) */
        w = imap_arb_pad1(&st->pad_arb[slot], mc, po, (float)mc,
                          snap->pad_arb_dead, (float)snap->pad_mouse_wake,
                          &wism);
        wb = w < 0 ? -w : w;
        bb = best < 0 ? -best : best;
        if (!dhave || wb > bb) {
            /* Kein Digital: Gewinner uebernehmen. Mit Digital: weiter die
             * Max-Abs-Regel (voll bzw. Gleichstand digital gewinnt - alle
             * Kandidaten klemmen auf +-voll, digital verliert nie). */
            best = w;
            mwon = wism;
            mvalid = 0;
        } else {
            mwon = 0;
            mvalid = 0;
        }
    } else if (po != 0) {
        /* Alte Max-Abs-Regel (pad_axis_arb=0, kein Pad, keine Pad-Quelle
         * oder keine Maus auf der Achse): po ist das strikte Maximum
         * beider Pad-Quellen (erste gewinnt Gleichstand) wie bisher. */
        int ao = po < 0 ? -po : po;
        if (!have || ao > (best < 0 ? -best : best)) {
            best = po;
            have = 1;
            mwon = mvalid = 0;
        }
    }
    (void)have;
    if (from_mouse) *from_mouse = mwon || mvalid;
    return best;
}

/* Einseitige Achse (Pedal 0..255): Maximum aller Quellen. */
static int imap_axis_pedal(const imap_axis_map_t *m, const imap_snap_t *snap)
{
    int best = 0, i;
    if (imap_bind_active(&m->neg, snap) ||
        imap_bind_active(&m->pos, snap))
        best = 0xFF;
    {
        for (i = 0; i < 2; i++) {
            if (!imap_src_live(m->pad[i].src, snap)) continue;
            {
                float v = m->pad[i].src >= IMAP_SRC_JOY
                              ? imap_joy_value(&m->pad[i], snap, 1)
                              : imap_analog_value(&m->pad[i], snap);
                int o;
                if (m->pad[i].src <= 3) {
                    /* Stick auf Pedal: nur positive Haelfte. */
                    if (v < 0) v = 0;
                }
                o = (int)(v * 255.0f + 0.5f);
                if (o > best) best = o;
            }
        }
    }
    return imap_clampi(best, 0, 0xFF);
}

/* W365 BIND-COMBO: Atom in die Unterdrueckungsliste (ohne Doppel). Eine generische Zusatztaste
 * (SHIFT/CTRL/ALT) im Akkord unterdrueckt auch ihre Links/Rechts-Variante (LCTRL als Einzelbelegung). */
static void imap_supp_add1(imap_snap_t *snap, int kind, int code)
{
    int d;
    for (d = 0; d < snap->nsupp; d++) {
        if (snap->supp[d].kind == kind && snap->supp[d].code == code) return;
    }
    if (snap->nsupp < 16) {
        snap->supp[snap->nsupp].kind = kind;
        snap->supp[snap->nsupp].code = code;
        snap->nsupp++;
    }
}

static void imap_supp_add(imap_snap_t *snap, const imap_atom_t *a)
{
    imap_supp_add1(snap, (int)a->kind, a->code);
    if (a->kind != IMAP_A_KEY) return;
    if (a->code == VK_SHIFT) {
        imap_supp_add1(snap, (int)a->kind, VK_LSHIFT);
        imap_supp_add1(snap, (int)a->kind, VK_RSHIFT);
    } else if (a->code == VK_CONTROL) {
        imap_supp_add1(snap, (int)a->kind, VK_LCONTROL);
        imap_supp_add1(snap, (int)a->kind, VK_RCONTROL);
    } else if (a->code == VK_MENU) {
        imap_supp_add1(snap, (int)a->kind, VK_LMENU);
        imap_supp_add1(snap, (int)a->kind, VK_RMENU);
    }
}

static void imap_supp_bind(const imap_bind_t *b, imap_snap_t *snap)
{
    int i;
    for (i = 0; i < b->n; i++) {
        const imap_chord_t *c = &b->alt[i];
        if (!c->chord || !imap_chord_active(c, snap, 0, 0)) continue;
        imap_supp_add(snap, &c->a);
        imap_supp_add(snap, &c->b);
    }
}

/* Aktive Akkorde des Profils sammeln -> deren Atome unterdruecken
 * reine Basis-Bindungen (s. imap_chord_active). Akkorde selbst werden
 * nie unterdrueckt (keine Rekursion). W365: alle digitalen Bindungen
 * (auch Gang-Direktwahl und Client-Aktionen), da der Launcher Kombis
 * jetzt ueberall lernt. Die Liste wird erst nach dem Sammeln gelesen
 * (imap_chord_active prueft supp nur fuer Nicht-Akkorde). */
static void imap_collect_suppression(const imap_profile_t *prof,
                                     imap_snap_t *snap)
{
    int bi, ax, k;
    snap->nsupp = 0;
    for (bi = 0; bi < 39; bi++) imap_supp_bind(&prof->btn[bi], snap);
    for (ax = 0; ax < IMAP_AX_COUNT; ax++) {
        imap_supp_bind(&prof->axis[ax].neg, snap);
        imap_supp_bind(&prof->axis[ax].pos, snap);
    }
    imap_supp_bind(&prof->gear_up, snap);
    imap_supp_bind(&prof->gear_down, snap);
    imap_supp_bind(&prof->tuner_up, snap);
    imap_supp_bind(&prof->tuner_down, snap);
    for (k = 0; k < 7; k++) imap_supp_bind(&prof->gear_direct[k], snap);
    imap_supp_bind(&prof->vr_recenter, snap);
    imap_supp_bind(&prof->pause, snap);
    imap_supp_bind(&prof->photo, snap);
    imap_supp_bind(&prof->feedback_shot, snap);
    imap_supp_bind(&prof->feedback_clip, snap);
    imap_supp_bind(&prof->aim_center, snap);
    imap_supp_bind(&prof->orig_view, snap);
    imap_supp_bind(&prof->quick_shot, snap);
    imap_supp_bind(&prof->replay_exit, snap);
    imap_supp_bind(&prof->net_hud, snap); /* W374 */
    imap_supp_bind(&prof->menu_back, snap); /* W438 */
    imap_supp_bind(&prof->chat, snap); /* W437 */
    imap_supp_bind(&prof->bot_menu, snap); /* W668 */
    imap_supp_bind(&prof->grain_gif, snap); /* W756 */
    for (k = 0; k < IMAP_LRP_N; k++) imap_supp_bind(&prof->lrp[k], snap); /* W457 */
}

/* W552 (GitHub #127): Geraete-Atom? 1 = Pad/SBC/Joystick (*rd = Geraet gerade lesbar), 0 = Taste/Maus. */
static int imap_atom_dev(const imap_atom_t *a, const imap_snap_t *snap, int *rd)
{
    switch (a->kind) {
    case IMAP_A_PADBTN:
    case IMAP_A_PADDPAD:
    case IMAP_A_PADTRIG:
        if (!snap->pad_present) *rd = 0;
        return 1;
    case IMAP_A_SBC:
        if (!snap->sbc_present) *rd = 0;
        return 1;
    case IMAP_A_JOY:
        if (!(snap->joy_mask & (1u << IMAP_JOY_SLOT(a->code)))) *rd = 0;
        return 1;
    default:
        return 0;
    }
}

/* W552 (GitHub #127) TOGGLE-FOCUS (s. Header). */
void imap_toggle_dev_eval(const imap_profile_t *prof, imap_state_t *st, imap_snap_t *snap)
{
    imap_snap_t loc;
    unsigned dev = 0, has = 0, oth = 0;
    int i, k;
    loc = *snap;
    imap_collect_suppression(prof, &loc); /* wie imap_profile_apply: Basis-Bindung schweigt im aktiven Akkord */
    for (i = 0; i < 5; i++) {
        const imap_bind_t *b = &prof->btn[34 + i];
        uint8_t last = st->tog_dlast[i];
        for (k = 0; k < b->n && k < 8; k++) {
            const imap_chord_t *c = &b->alt[k];
            int rd = 1, isdev = imap_atom_dev(&c->a, &loc, &rd);
            if (c->chord && imap_atom_dev(&c->b, &loc, &rd)) isdev = 1;
            if (!isdev) {
                if (imap_chord_active(c, &loc, 0, 0)) oth |= 1u << i;
                continue;
            }
            has |= 1u << i;
            if (rd && !snap->tog_blind) { /* lesbar: Pegel uebernehmen, sonst letzter Stand */
                if (imap_chord_active(c, &loc, 0, 0)) last |= (uint8_t)(1u << k);
                else last &= (uint8_t)~(1u << k);
            }
            if (last & (1u << k)) dev |= 1u << i;
        }
        if (loc.key(256 + 34 + i, loc.ctx)) oth |= 1u << i; /* Testfolge-Virtual wie imap_profile_apply */
        st->tog_dlast[i] = last;
    }
    snap->tog_ext = 1;
    snap->tog_dev = dev;
    snap->tog_hasdev = has;
    snap->tog_oth = oth;
    snap->tog_state = imap_tog_state_eff(prof); /* W558: + Original-Controller-Kippschalter automatisch */
}

/* W558 SBC-TOGGLES (s. Header). */
static int imap_atom_sbc_switch(const imap_atom_t *a)
{
    return a->kind == IMAP_A_SBC && a->code >= 34 && a->code <= 38;
}
unsigned imap_tog_auto_mask(const imap_profile_t *prof)
{
    unsigned m = 0;
    int i, k;
    if (!prof) return 0;
    for (i = 0; i < 5; i++) {
        const imap_bind_t *b = &prof->btn[34 + i];
        for (k = 0; k < b->n && k < 8; k++) {
            const imap_chord_t *c = &b->alt[k];
            if (imap_atom_sbc_switch(&c->a) || (c->chord && imap_atom_sbc_switch(&c->b))) m |= 1u << i;
        }
    }
    return m;
}
unsigned imap_tog_state_eff(const imap_profile_t *prof)
{
    if (!prof) return 0;
    return (prof->tog_state | (imap_tog_auto_mask(prof) & ~prof->tog_pulse)) & 0x1Fu;
}

/* W437 LOC-CHAT: offene Chatzeile -> das Spiel bekommt keine Eingabe (wie bei offenem ESC-Menue): Tasten,
 * Maustasten/-deltas/-rad, Pad, Original-Controller und Joystick tragen nichts bei. Rastschalter, Gang und
 * Zielhebel-Akku behalten ihren Stand (keine neue Flanke). Rein, deterministisch. */
static int imap_key_none(int vk, void *ctx)
{
    (void)vk;
    (void)ctx;
    return 0;
}
static int imap_vk_none(int vk)
{
    (void)vk;
    return 0;
}
void imap_snap_block_ui(imap_snap_t *s)
{
    s->key = imap_key_none;
    s->ctx = NULL;
    s->real_vk = imap_vk_none;
    s->real_blocked = 1;
    s->raw_dx = s->raw_dy = 0;
    s->wheel_mask = s->wheel_step = 0;
    s->pad_present = 0;
    memset(&s->pad, 0, sizeof s->pad);
    s->sbc_present = 0;
    s->sbc[0] = s->sbc[1] = s->sbc[2] = 0;
    s->joy_mask = 0;
}

/* W558 SBC-TOGGLES (s. Header): nur die Tastatur pausieren. */
void imap_snap_block_keys(imap_snap_t *s)
{
    s->key = imap_key_none;
    s->ctx = NULL;
}

void imap_profile_apply(imap_block_t *blk, imap_state_t *st,
                        const imap_profile_t *prof, const imap_snap_t *snap)
{
    int bi, lb, rb, mb, x1, x2, o;
    int p4_full, p5_full, p4_edge, p5_edge, i;
    imap_snap_t loc;

    loc = *snap;
    imap_collect_suppression(prof, &loc);
    snap = &loc;

    memset(blk, 0, sizeof *blk);
    blk->aiming_x = 0x7F;
    blk->aiming_y = 0x7F;

    /* Tasten (ODER aller Quellen). */
    for (bi = 0; bi < 39; bi++) {
        if (bi == 4 || bi == 5) continue; /* I/H unten (Taster/Toggle) */
        if (bi == 0 && snap->bi0_nomouse) { /* W299: Maus beendet das Spiel-Replay nicht */
            if (imap_bind_active_nomouse(&prof->btn[0], snap)) imap_btn(blk, 0);
            continue;
        }
        if (imap_bind_active(&prof->btn[bi], snap)) imap_btn(blk, bi);
    }
    /* Replay-Virtuals 256+bi (Test-Infrastruktur, direkt). */
    for (bi = 0; bi < 39; bi++) {
        if (snap->key(256 + bi, snap->ctx)) imap_btn(blk, bi);
    }
    /* Luke/Zuendung: Taster (Moment) oder Rastschalter (Flanke). Die Flanke
     * sieht nur echte Bindungen (keine 256+bi-Virtuals). */
    p4_full = imap_bind_active(&prof->btn[4], snap);
    p5_full = imap_bind_active(&prof->btn[5], snap);
    p4_edge = p5_edge = 0;
    for (i = 0; i < prof->btn[4].n; i++) {
        if (imap_chord_active(&prof->btn[4].alt[i], snap, 0, 1)) {
            p4_edge = 1;
            break;
        }
    }
    for (i = 0; i < prof->btn[5].n; i++) {
        if (imap_chord_active(&prof->btn[5].alt[i], snap, 0, 1)) {
            p5_edge = 1;
            break;
        }
    }
    if (snap->sbc_momentary) {
        if (p5_full) blk->buttons[0] |= (1u << 5);
        if (p4_full) blk->buttons[0] |= (1u << 4);
    } else {
        if (p5_edge && !st->prev_ign) st->toggle ^= (1u << 5);
        if (p4_edge && !st->prev_hatch) st->toggle ^= (1u << 4);
        blk->buttons[0] |= st->toggle;
    }
    st->prev_ign = p5_edge;
    st->prev_hatch = p4_edge;

    /* Maus-Akku. Maustasten kommen AUSSCHLIESSLICH aus MOUSE:LEFT/RIGHT/MIDDLE-Bindungen
     * (frei belegbar; die Profile binden sie auf bi0/bi1/bi2). lb/rb/mb hier ignorieren. */
    imap_mouse_update(st, snap, &lb, &rb, &mb, &x1, &x2);
    (void)lb;
    (void)rb;
    (void)mb;
    (void)x1;
    (void)x2;

    /* W271: Aktion aim_center (steigende Flanke) -> virtueller Hebel von
     * Maus und relativem Stick zur Mitte; danach relative Sticks. */
    st->aim_centered = 0;
    if (prof->aim_center.n) {
        int lvl = imap_bind_active(&prof->aim_center, snap) ? 1 : 0;
        if (lvl && !st->prev_aim_center) {
            st->m_ax = 0x7F;
            st->m_ay = 0x7F;
            st->m_fx = st->m_fy = 0.0f;
            st->aim_centered = 1;
        }
        st->prev_aim_center = lvl;
    }
    imap_stick_rate_step(st, prof, snap);

    /* Achsen. */
    {
        int fmx = 0, fmy = 0;
        o = imap_axis_centered(IMAP_AX_AIM_X, &prof->axis[IMAP_AX_AIM_X], st,
                               snap, 127, 128, &fmx);
        blk->aiming_x = (uint8_t)imap_clampi(0x7F + o, 0, 0xFF);
        o = imap_axis_centered(IMAP_AX_AIM_Y, &prof->axis[IMAP_AX_AIM_Y], st,
                               snap, 127, 128, &fmy);
        blk->aiming_y = (uint8_t)imap_clampi(0x7F + o, 0, 0xFF);
        st->m_aim_src = (uint8_t)((fmx ? 1 : 0) | (fmy ? 2 : 0));
    }
    o = imap_axis_centered(IMAP_AX_ROT, &prof->axis[IMAP_AX_ROT], st, snap,
                           127, 127, NULL);
    blk->rot_lever = (int8_t)imap_clampi(o, -127, 127);
    o = imap_axis_centered(IMAP_AX_SIGHT_X, &prof->axis[IMAP_AX_SIGHT_X], st,
                           snap, 127, 127, NULL);
    blk->sight_x = (int8_t)imap_clampi(o, -127, 127);
    o = imap_axis_centered(IMAP_AX_SIGHT_Y, &prof->axis[IMAP_AX_SIGHT_Y], st,
                           snap, 127, 127, NULL);
    blk->sight_y = (int8_t)imap_sight_y_block(o);
    blk->pedal_l =
        (uint8_t)imap_axis_pedal(&prof->axis[IMAP_AX_PEDAL_L], snap);
    blk->pedal_m =
        (uint8_t)imap_axis_pedal(&prof->axis[IMAP_AX_PEDAL_M], snap);
    blk->pedal_r =
        (uint8_t)imap_axis_pedal(&prof->axis[IMAP_AX_PEDAL_R], snap);
    imap_slide_assist(st, blk, imap_bind_active(&prof->axis[IMAP_AX_PEDAL_L].neg, snap) ||
                      imap_bind_active(&prof->axis[IMAP_AX_PEDAL_L].pos, snap), snap->slide_assist);

    /* Gang/Tuner (Flanken auf ODER-Signal, Direktwahl gewinnt). */
    {
        int up, dn, tu, td, wup = 0, wdn = 0, wtu = 0, wtd = 0;
        /* W546 (#124): per Direktwahl gehaltener Gang des Vor-Polls (Hysterese), vor den Flanken gelesen */
        int dprev = (st->gear_direct_hit && st->gear >= 7 && st->gear <= 13) ? st->gear - 7 : -1;
        if (loc.wheel_mask || loc.wheel_step) {
            /* W384 (GH #63): Rad-Quellen zaehlen direkt je Raste (wheel_step), nicht ueber
             * die 2+2-Frame-Impulse (schnelles Drehen lief sonst bis ~1 s hinterher).
             * Pegel/Flanken der uebrigen Quellen ohne Rad-Impulse. */
            unsigned wm = loc.wheel_mask;
            loc.wheel_mask = loc.wheel_step;
            wup = imap_bind_active(&prof->gear_up, snap);
            wdn = imap_bind_active(&prof->gear_down, snap);
            wtu = imap_bind_active(&prof->tuner_up, snap);
            wtd = imap_bind_active(&prof->tuner_down, snap);
            loc.wheel_mask = 0;
            up = imap_bind_active(&prof->gear_up, snap);
            dn = imap_bind_active(&prof->gear_down, snap);
            tu = imap_bind_active(&prof->tuner_up, snap);
            td = imap_bind_active(&prof->tuner_down, snap);
            loc.wheel_mask = wm;
            wup = wup && !up; /* nur der Rad-Anteil (gehaltene Taste zaehlt per Flanke) */
            wdn = wdn && !dn;
            wtu = wtu && !tu;
            wtd = wtd && !td;
        } else {
            up = imap_bind_active(&prof->gear_up, snap);
            dn = imap_bind_active(&prof->gear_down, snap);
            tu = imap_bind_active(&prof->tuner_up, snap);
            td = imap_bind_active(&prof->tuner_down, snap);
        }
        if (((up && !st->prev_qup) || wup) && st->gear < 13) st->gear++;
        st->prev_qup = up;
        if (((dn && !st->prev_qdn) || wdn) && st->gear > 7) st->gear--;
        st->prev_qdn = dn;
        if (((tu && !st->prev_tup) || wtu) && st->tuner < 12) st->tuner++;
        st->prev_tup = tu;
        if (((td && !st->prev_tdn) || wtd) && st->tuner > 0) st->tuner--;
        st->prev_tdn = td;
        st->gear_direct_hit = 0;
        if (prof->gear_hyst > 0 && dprev >= 0 &&
            imap_bind_active_hyst(&prof->gear_direct[dprev], snap, prof->gear_hyst)) {
            st->gear = (uint8_t)(7 + dprev); /* W546: Gang bleibt innerhalb der Hysterese */
            st->gear_direct_hit = 1;
        } else {
            for (i = 0; i < 7; i++) {
                if (imap_bind_active(&prof->gear_direct[i], snap)) {
                    st->gear = (uint8_t)(7 + i);
                    st->gear_direct_hit = 1; /* W221: auto_gear setzt aus */
                    break;
                }
            }
        }
    }
    blk->gear = st->gear;
    blk->tuner = st->tuner;
}

/* W159: Client-Aktion "vr_recenter" (VR: Blick zentrieren). Steigende Flanke
 * des Bindungs-Pegels (gleiche Semantik wie Tasten: ODER, Akkord-
 * Unterdrueckung, BACK-Shift-Ebene, cond). */
int imap_action_vr_recenter(const imap_profile_t *prof, imap_state_t *st,
                            const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->vr_recenter.n == 0) {
        st->prev_vr_recenter = 0;
        return 0;
    }
    loc = *snap;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->vr_recenter, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_vr_recenter) ? 1 : 0;
    st->prev_vr_recenter = lvl;
    return hit;
}

/* W560 SMALL-2: Original-Controller-Tasten, die allein (kein Akkord, keine
 * Bedingung) auf vr_recenter liegen. Der Hook nimmt sie bei aktivem VR aus
 * dem direkten Weg (sbc_merge), damit der Knopf nur zentriert. */
void imap_sbc_vr_mask(const imap_profile_t *prof, uint16_t mask[3])
{
    int i;
    mask[0] = mask[1] = mask[2] = 0;
    if (!prof) return;
    for (i = 0; i < prof->vr_recenter.n && i < IMAP_MAX_ALT; i++) {
        const imap_chord_t *c = &prof->vr_recenter.alt[i];
        if (c->chord || c->cond || c->a.kind != IMAP_A_SBC) continue;
        if (c->a.code < 0 || c->a.code > 38) continue;
        mask[c->a.code / 16] |= (uint16_t)(1u << (c->a.code % 16));
    }
}

/* W188 GAME-MENU: Client-Aktion "pause" (nur Pad-/Controller-Quellen; Tasten
 * wertet das Fenster aus, s. input_map.h). */
static int imap_key_off(int vk, void *ctx)
{
    (void)vk;
    (void)ctx;
    return 0;
}

int imap_action_pause(const imap_profile_t *prof, imap_state_t *st,
                      const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->pause.n == 0) {
        st->prev_pause = 0;
        return 0;
    }
    loc = *snap;
    loc.key = imap_key_off;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->pause, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_pause) ? 1 : 0;
    st->prev_pause = lvl;
    return hit;
}

/* W195 PHOTO-MODE: Client-Aktion "photo" (nur Pad-/Controller-Quellen, wie "pause"). */
int imap_action_photo(const imap_profile_t *prof, imap_state_t *st,
                      const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->photo.n == 0) {
        st->prev_photo = 0;
        return 0;
    }
    loc = *snap;
    loc.key = imap_key_off;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->photo, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_photo) ? 1 : 0;
    st->prev_photo = lvl;
    return hit;
}

int imap_action_feedback_shot(const imap_profile_t *prof, imap_state_t *st,
                      const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->feedback_shot.n == 0) {
        st->prev_feedback_shot = 0;
        return 0;
    }
    loc = *snap;
    loc.key = imap_key_off;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->feedback_shot, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_feedback_shot) ? 1 : 0;
    st->prev_feedback_shot = lvl;
    return hit;
}

int imap_action_feedback_clip(const imap_profile_t *prof, imap_state_t *st,
                      const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->feedback_clip.n == 0) {
        st->prev_feedback_clip = 0;
        return 0;
    }
    loc = *snap;
    loc.key = imap_key_off;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->feedback_clip, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_feedback_clip) ? 1 : 0;
    st->prev_feedback_clip = lvl;
    return hit;
}

/* W283 ORIG-KEY-BIND: Aktion "orig_view" (Pad/Controller/Joystick, Flanke). */
int imap_action_orig_view(const imap_profile_t *prof, imap_state_t *st,
                          const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->orig_view.n == 0) {
        st->prev_orig_view = 0;
        return 0;
    }
    loc = *snap;
    loc.key = imap_key_off;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->orig_view, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_orig_view) ? 1 : 0;
    st->prev_orig_view = lvl;
    return hit;
}

/* W290 QUICK-SHOT: Aktion "quick_shot" (Pad/Controller/Joystick, Flanke). */
int imap_action_quick_shot(const imap_profile_t *prof, imap_state_t *st,
                           const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->quick_shot.n == 0) {
        st->prev_quick_shot = 0;
        return 0;
    }
    loc = *snap;
    loc.key = imap_key_off;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->quick_shot, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_quick_shot) ? 1 : 0;
    st->prev_quick_shot = lvl;
    return hit;
}

/* W668 BOT-NEXT: Aktion "bot_menu" (Pad/Controller/Joystick, Flanke; Tasten wertet das Fenster aus). */
int imap_action_bot_menu(const imap_profile_t *prof, imap_state_t *st, const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->bot_menu.n == 0) {
        st->prev_bot_menu = 0;
        return 0;
    }
    loc = *snap;
    loc.key = imap_key_off;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->bot_menu, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_bot_menu) ? 1 : 0;
    st->prev_bot_menu = lvl;
    return hit;
}

/* W756 GRAIN-GIF: Aktion "grain_gif" (Pad/Controller/Joystick, Flanke; Tasten wertet das Fenster aus). */
int imap_action_grain_gif(const imap_profile_t *prof, imap_state_t *st, const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->grain_gif.n == 0) {
        st->prev_grain_gif = 0;
        return 0;
    }
    loc = *snap;
    loc.key = imap_key_off;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->grain_gif, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_grain_gif) ? 1 : 0;
    st->prev_grain_gif = lvl;
    return hit;
}

/* W374 LOC-NET-OVERLAY: Aktion "net_hud" (Pad/Controller/Joystick, Flanke; Tasten wertet das Fenster aus). */
int imap_action_net_hud(const imap_profile_t *prof, imap_state_t *st, const imap_snap_t *snap)
{
    imap_snap_t loc;
    int lvl, hit;
    if (prof->net_hud.n == 0) {
        st->prev_net_hud = 0;
        return 0;
    }
    loc = *snap;
    loc.key = imap_key_off;
    imap_collect_suppression(prof, &loc);
    lvl = imap_bind_active(&prof->net_hud, &loc) ? 1 : 0;
    hit = (lvl && !st->prev_net_hud) ? 1 : 0;
    st->prev_net_hud = lvl;
    return hit;
}

/* W299 REPLAY: Aktion "replay_exit" (Pegel, alle Quellen inkl. Tastatur; der Hook prueft die Wiedergabe). */
int imap_action_replay_exit(const imap_profile_t *prof, const imap_snap_t *snap)
{
    imap_snap_t loc;
    if (prof->replay_exit.n == 0) return 0;
    loc = *snap;
    imap_collect_suppression(prof, &loc);
    return imap_bind_active(&prof->replay_exit, &loc) ? 1 : 0;
}

/* W457 LOC-REPLAY-CTRL: Pegel der Replay-Aktion i (alle Quellen inkl. Tastatur; der Aufrufer prueft den Viewer). */
int imap_action_lrp(const imap_profile_t *prof, const imap_snap_t *snap, int i)
{
    imap_snap_t loc;
    if (!prof || !snap || i < 0 || i >= IMAP_LRP_N || prof->lrp[i].n == 0) return 0;
    loc = *snap;
    imap_collect_suppression(prof, &loc);
    return imap_bind_active(&prof->lrp[i], &loc) ? 1 : 0;
}

/* W457: SBC-Direkttasten des LoC-Replay-Viewers (rein, testbar; Beschreibung input_map.h). */
static void imap_lrp_set_bi(uint16_t b[3], int bi)
{
    if (bi >= 0 && bi < 39) b[bi >> 4] |= (uint16_t)(1u << (bi & 15));
}

int imap_lrp_bits(const int lvl[IMAP_LRP_N], int exit_lvl, int sel, uint16_t b[3])
{
    int n = 0;
    if (!lvl || !b) return 0;
    if (lvl[IMAP_LRP_PAUSE]) { imap_lrp_set_bi(b, LRP_BI_PAUSE); n++; }
    if (lvl[IMAP_LRP_NEXT] || lvl[IMAP_LRP_PREV]) { imap_lrp_set_bi(b, LRP_BI_PLAYER); n++; }
    if (lvl[IMAP_LRP_PREV]) { imap_lrp_set_bi(b, LRP_BI_BACK); n++; } /* Chaff gehalten: Punkt rueckwaerts */
    if (lvl[IMAP_LRP_CAMERA]) { imap_lrp_set_bi(b, LRP_BI_CAMERA); n++; }
    if (lvl[IMAP_LRP_SPEED]) { imap_lrp_set_bi(b, LRP_BI_SPEED); n++; }
    if (exit_lvl) { /* erst "Beenden" waehlen (Direkttaste loest Punkt 8 nicht aus), dann Hauptwaffe */
        imap_lrp_set_bi(b, sel == LRP_ITEM_EXIT ? LRP_BI_MAIN : LRP_BI_EXITSEL);
        n++;
    }
    return n;
}

/* W283: Umschalt/Strg/Alt-Tasten -> Bit (0 = keine Zusatztaste). */
static int imap_vk_mod_bit(int vk)
{
    switch (vk) {
    case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return 1;
    case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return 2;
    case VK_MENU: case VK_LMENU: case VK_RMENU: return 4;
    default: return 0;
    }
}

int imap_bind_key_combos(const imap_bind_t *b, int *vks, int *mods, int cap)
{
    int i, n = 0;
    for (i = 0; b && i < b->n && n < cap; i++) {
        const imap_chord_t *c = &b->alt[i];
        if (c->a.kind != IMAP_A_KEY || c->a.code <= 0 || c->a.code >= 256) continue;
        if (!c->chord) {
            vks[n] = c->a.code;
            mods[n++] = 0;
        } else if (c->b.kind == IMAP_A_KEY && c->b.code > 0 && c->b.code < 256) {
            int ma = imap_vk_mod_bit(c->a.code), mb = imap_vk_mod_bit(c->b.code);
            if (ma && !mb) { /* SHIFT+F8 */
                vks[n] = c->b.code;
                mods[n++] = ma;
            } else if (mb && !ma) { /* F8+SHIFT (gleichwertig) */
                vks[n] = c->a.code;
                mods[n++] = mb;
            }
        }
    }
    return n;
}

int imap_orig_key_is_default(const char *k)
{
    char t[32];
    int n = 0;
    if (!k) return 0;
    for (; *k && n < (int)sizeof t - 1; k++) {
        if (*k == ' ' || *k == 9) continue; /* Leerzeichen, Tab */
        t[n++] = (char)((*k >= 'a' && *k <= 'z') ? *k - 32 : *k);
    }
    t[n] = 0;
    return strcmp(t, "SHIFT+F8") == 0;
}

int imap_orig_view_is_default(const imap_bind_t *b)
{
    int vk, mod;
    if (!b || b->n != 1 || b->alt[0].cond) return 0;
    if (imap_bind_key_combos(b, &vk, &mod, 1) != 1) return 0;
    return b->alt[0].chord && vk == VK_F8 && mod == 1;
}

int imap_orig_view_resolve(imap_profile_t *prof, const char *orig_key)
{
    if (prof->orig_view_set &&
        !(imap_orig_view_is_default(&prof->orig_view) && orig_key &&
          !imap_orig_key_is_default(orig_key))) {
        return 1;
    }
    prof->orig_view.n = 0; /* Rueckfall orig_key: nur das Fenster wertet aus */
    return 0;
}

int imap_bind_keys(const imap_bind_t *b, int *vks, int cap, unsigned *padmask)
{
    int i, n = 0;
    if (padmask) *padmask = 0;
    for (i = 0; b && i < b->n; i++) {
        const imap_chord_t *c = &b->alt[i];
        if (c->chord) continue;
        if (c->a.kind == IMAP_A_KEY && c->a.code > 0 && c->a.code < 256 && n < cap) {
            vks[n++] = c->a.code;
        } else if ((c->a.kind == IMAP_A_PADBTN || c->a.kind == IMAP_A_PADDPAD) && padmask) {
            *padmask |= (unsigned)c->a.code;
        }
    }
    return n;
}

/* ---- Profil-Parser ---- */

static int imap_strieq(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = *a++, cb = *b++;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if (ca != cb) return 0;
    }
    return *a == *b;
}

static int imap_isspace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static void imap_trim(char *s)
{
    char *e;
    while (*s && imap_isspace(*s)) memmove(s, s + 1, strlen(s));
    e = s + strlen(s);
    while (e > s && imap_isspace(e[-1])) *--e = '\0';
}

/* Tastenname -> VK (Buchstaben/Ziffern, Namen, Dezimal/Hex). -1 = unbekannt. */
static int imap_key_code(const char *name)
{
    static const struct { const char *n; int vk; } tab[] = {
        {"SPACE", VK_SPACE}, {"ENTER", VK_RETURN}, {"RETURN", VK_RETURN},
        {"TAB", VK_TAB}, {"SHIFT", VK_SHIFT}, {"CTRL", VK_CONTROL},
        {"CONTROL", VK_CONTROL}, {"LCTRL", VK_LCONTROL}, {"RCTRL", VK_RCONTROL},
        {"ALT", VK_MENU}, {"ESC", VK_ESCAPE},
        {"ESCAPE", VK_ESCAPE}, {"LEFT", VK_LEFT}, {"RIGHT", VK_RIGHT},
        {"UP", VK_UP}, {"DOWN", VK_DOWN}, {"BACKSPACE", VK_BACK},
        {"INSERT", VK_INSERT}, {"DELETE", VK_DELETE}, {"HOME", VK_HOME},
        {"END", VK_END}, {"PAGEUP", VK_PRIOR}, {"PAGEDOWN", VK_NEXT},
        {"F1", VK_F1}, {"F2", VK_F2}, {"F3", VK_F3}, {"F4", VK_F4},
        {"F5", VK_F5}, {"F6", VK_F6}, {"F7", VK_F7}, {"F8", VK_F8},
        {"F9", VK_F9}, {"F10", VK_F10}, {"F11", VK_F11}, {"F12", VK_F12},
        {"PAUSE", VK_PAUSE}, /* W188 GAME-MENU */
        {"SNAPSHOT", VK_SNAPSHOT}, /* W290: Druck-Taste (Schnell-Screenshot belegbar) */
        {NULL, 0}
    };
    int i;
    if (!name[0]) return -1;
    if (!name[1]) {
        char c = name[0];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
        return -1;
    }
    for (i = 0; tab[i].n; i++) {
        if (imap_strieq(name, tab[i].n)) return tab[i].vk;
    }
    if ((name[0] >= '0' && name[0] <= '9') ||
        (name[0] == '0' && (name[1] == 'x' || name[1] == 'X'))) {
        char *end = NULL;
        long v = strtol(name, &end, 0);
        if (end && !*end && v >= 0 && v < 512) return (int)v;
    }
    return -1;
}

/* W193 PAUSE-LIVE: Tastenname -> VK fuer Client-Tasten ausserhalb der Profile (menu_peek_key). */
int imap_key_name(const char *name)
{
    return name ? imap_key_code(name) : -1;
}

static int imap_padbtn_code(const char *name, int *is_dpad)
{
    *is_dpad = 0;
    if (imap_strieq(name, "A")) return IMAP_PAD_A;
    if (imap_strieq(name, "B")) return IMAP_PAD_B;
    if (imap_strieq(name, "X")) return IMAP_PAD_X;
    if (imap_strieq(name, "Y")) return IMAP_PAD_Y;
    if (imap_strieq(name, "LB")) return IMAP_PAD_LB;
    if (imap_strieq(name, "RB")) return IMAP_PAD_RB;
    if (imap_strieq(name, "BACK")) return IMAP_PAD_BACK;
    if (imap_strieq(name, "START")) return IMAP_PAD_START;
    if (imap_strieq(name, "L3")) return IMAP_PAD_L3;
    if (imap_strieq(name, "R3")) return IMAP_PAD_R3;
    *is_dpad = 1;
    if (imap_strieq(name, "DU") || imap_strieq(name, "DUP"))
        return IMAP_PAD_DU;
    if (imap_strieq(name, "DD") || imap_strieq(name, "DDOWN"))
        return IMAP_PAD_DD;
    if (imap_strieq(name, "DL") || imap_strieq(name, "DLEFT"))
        return IMAP_PAD_DL;
    if (imap_strieq(name, "DR") || imap_strieq(name, "DRIGHT"))
        return IMAP_PAD_DR;
    return -1;
}

static int imap_analog_src(const char *name)
{
    if (imap_strieq(name, "LX")) return 0;
    if (imap_strieq(name, "LY")) return 1;
    if (imap_strieq(name, "RX")) return 2;
    if (imap_strieq(name, "RY")) return 3;
    if (imap_strieq(name, "LT")) return 4;
    if (imap_strieq(name, "RT")) return 5;
    return -1;
}

/* Klarnamen der 39 Controller-Tasten (Element-Aliase und W159
 * SBC-Quellnamen teilen sich diese Tabelle). */
static const struct { const char *n; int bi; } kBiAlias[] = {
    {"mainweapon", 0}, {"subweapon", 1}, {"lockon", 2}, {"eject", 3},
    {"hatch", 4}, {"ignition", 5}, {"start", 6}, {"openclose", 7},
    {"mapzoom", 8}, {"mode", 9}, {"submon", 10}, {"zoomin", 11},
    {"zoomout", 12}, {"fss", 13}, {"manip", 14}, {"linecolor", 15},
    {"washing", 16}, {"exting", 17}, {"extinguisher", 17}, {"chaff", 18},
    {"tankdetach", 19}, {"override", 20}, {"night", 21},
    {"nightscope", 21}, {"f1", 22}, {"f2", 23}, {"f3", 24},
    {"mainwc", 25}, {"subwc", 26}, {"magazine", 27},
    {"comm1", 28}, {"comm2", 29}, {"comm3", 30}, {"comm4", 31},
    {"comm5", 32}, {"sightbtn", 33}, {"togfilter", 34},
    {"togoxygen", 35}, {"togfuel", 36}, {"togbuffer", 37},
    {"togloc", 38}, {"togvtloc", 38},
    {NULL, 0}
};

/* W159: Client-Aktionen (Elemente ausserhalb des Controller-Blocks). */
enum {
    IMAP_ACT_VR_RECENTER = 0,
    IMAP_ACT_PAUSE = 1, /* W188 GAME-MENU */
    IMAP_ACT_PHOTO = 2, /* W195 PHOTO-MODE */
    IMAP_ACT_FEEDBACK_SHOT = 3,
    IMAP_ACT_FEEDBACK_CLIP = 4,
    IMAP_ACT_AIM_CENTER = 5, /* W271: Waffenarm zur Mitte */
    IMAP_ACT_ORIG_VIEW = 6,  /* W283: Original-Optik <-> eigene Einstellungen */
    IMAP_ACT_QUICK_SHOT = 7, /* W290: Schnell-Screenshot */
    IMAP_ACT_REPLAY_EXIT = 8, /* W299: Spiel-Replay beenden */
    IMAP_ACT_NET_HUD = 9, /* W374: Netz-Overlay */
    IMAP_ACT_MENU_BACK = 10, /* W438: LoC-Menue-Pad B (Zurueck) */
    IMAP_ACT_CHAT = 11, /* W437: Chatzeile (LoC online) */
    IMAP_ACT_LRP0 = 12, /* W457: Replay-Aktionen LoC, IMAP_ACT_LRP0 + imap_lrp_t (bis + IMAP_LRP_N - 1) */
    IMAP_ACT_BOT_MENU = IMAP_ACT_LRP0 + IMAP_LRP_N, /* W668: Bot-Overlay */
    IMAP_ACT_GRAIN_GIF /* W756: Korn-GIF */
};

static const char *const kLrpNames[IMAP_LRP_N] = IMAP_LRP_NAMES; /* W457 */
static const char *const kLrpDefaults[IMAP_LRP_N] = IMAP_LRP_DEFAULTS;

const char *imap_lrp_name(int i)
{
    return (i >= 0 && i < IMAP_LRP_N) ? kLrpNames[i] : NULL;
}

/* Elementname -> Ziel. btn_i >= 0: Taste; axis >= 0 (+negpos 0/1/2 =
 * analog/neg/pos); gear: 0=up 1=down 2+r/n/1..5; tuner: 0=up 1=down;
 * action >= 0: Client-Aktion (kein Controller-Element). */
typedef struct {
    int btn_i, axis, negpos, gear, tuner, action;
} imap_elem_t;

static int imap_elem_parse(const char *name, imap_elem_t *e)
{
    int i;
    memset(e, 0, sizeof *e);
    e->btn_i = -1;
    e->axis = -1;
    e->negpos = 0;
    e->gear = -1;
    e->tuner = -1;
    e->action = -1;
    if (imap_strieq(name, "vr_recenter")) { /* W159: VR: Blick zentrieren */
        e->action = IMAP_ACT_VR_RECENTER;
        return 0;
    }
    if (imap_strieq(name, "pause")) { /* W188: Spiel anhalten/fortsetzen */
        e->action = IMAP_ACT_PAUSE;
        return 0;
    }
    if (imap_strieq(name, "feedback_shot")) { e->action = IMAP_ACT_FEEDBACK_SHOT; return 0; }
    if (imap_strieq(name, "feedback_clip")) { e->action = IMAP_ACT_FEEDBACK_CLIP; return 0; }
    if (imap_strieq(name, "aim_center")) { /* W271: Arm zur Mitte */
        e->action = IMAP_ACT_AIM_CENTER;
        return 0;
    }
    if (imap_strieq(name, "orig_view")) { /* W283: Vergleichstaste */
        e->action = IMAP_ACT_ORIG_VIEW;
        return 0;
    }
    if (imap_strieq(name, "quick_shot")) { /* W290: Schnell-Screenshot */
        e->action = IMAP_ACT_QUICK_SHOT;
        return 0;
    }
    if (imap_strieq(name, "replay_exit")) { /* W299: Replay beenden */
        e->action = IMAP_ACT_REPLAY_EXIT;
        return 0;
    }
    if (imap_strieq(name, "net_hud")) { /* W374: Netz-Overlay */
        e->action = IMAP_ACT_NET_HUD;
        return 0;
    }
    if (imap_strieq(name, "grain_gif")) { /* W756: Korn-GIF */
        e->action = IMAP_ACT_GRAIN_GIF;
        return 0;
    }
    if (imap_strieq(name, "bot_menu")) { /* W668: Bot-Overlay */
        e->action = IMAP_ACT_BOT_MENU;
        return 0;
    }
    if (imap_strieq(name, "menu_back")) { /* W438: LoC-Menue-Pad B */
        e->action = IMAP_ACT_MENU_BACK;
        return 0;
    }
    if (imap_strieq(name, "chat")) { /* W437: Chatzeile */
        e->action = IMAP_ACT_CHAT;
        return 0;
    }
    for (i = 0; i < IMAP_LRP_N; i++) { /* W457: Replay-Aktionen LoC */
        if (imap_strieq(name, kLrpNames[i])) {
            e->action = IMAP_ACT_LRP0 + i;
            return 0;
        }
    }
    if (imap_strieq(name, "photo")) { /* W195: Fotomodus */
        e->action = IMAP_ACT_PHOTO;
        return 0;
    }
    if ((name[0] == 'b' || name[0] == 'B') &&
        (name[1] == 'i' || name[1] == 'I')) {
        char *end = NULL;
        long v = strtol(name + 2, &end, 10);
        if (end && !*end && v >= 0 && v < 39) {
            e->btn_i = (int)v;
            return 0;
        }
        return -1;
    }
    for (i = 0; kBiAlias[i].n; i++) {
        if (imap_strieq(name, kBiAlias[i].n)) {
            e->btn_i = kBiAlias[i].bi;
            return 0;
        }
    }
    {
        /* Achsen, optional .neg/.pos (auch _neg/_pos). */
        static const struct { const char *n; int ax; } axes[] = {
            {"aim_x", IMAP_AX_AIM_X}, {"aim_y", IMAP_AX_AIM_Y},
            {"rot", IMAP_AX_ROT}, {"sight_x", IMAP_AX_SIGHT_X},
            {"sight_y", IMAP_AX_SIGHT_Y}, {"pedal_l", IMAP_AX_PEDAL_L},
            {"pedal_m", IMAP_AX_PEDAL_M}, {"pedal_r", IMAP_AX_PEDAL_R},
            {NULL, 0}
        };
        char base[32];
        const char *dot;
        size_t bl;
        strncpy_s(base, sizeof base, name, sizeof base - 1);
        dot = strchr(base, '.');
        if (!dot) dot = strchr(base, '_');
        /* Vorsicht: Namen enthalten '_' (aim_x) - Suffix nur am Ende. */
        dot = NULL;
        bl = strlen(base);
        if (bl > 4 && (imap_strieq(base + bl - 4, ".neg") ||
                       imap_strieq(base + bl - 4, "_neg"))) {
            e->negpos = 1;
            base[bl - 4] = '\0';
        } else if (bl > 4 && (imap_strieq(base + bl - 4, ".pos") ||
                              imap_strieq(base + bl - 4, "_pos"))) {
            e->negpos = 2;
            base[bl - 4] = '\0';
        }
        for (i = 0; axes[i].n; i++) {
            if (imap_strieq(base, axes[i].n)) {
                e->axis = axes[i].ax;
                return 0;
            }
        }
        (void)dot;
    }
    if (imap_strieq(name, "gear.up") || imap_strieq(name, "gear_up")) {
        e->gear = 0;
        return 0;
    }
    if (imap_strieq(name, "gear.down") || imap_strieq(name, "gear_down")) {
        e->gear = 1;
        return 0;
    }
    if (imap_strieq(name, "gear.r")) {
        e->gear = 2;
        return 0;
    }
    if (imap_strieq(name, "gear.n")) {
        e->gear = 3;
        return 0;
    }
    if (strlen(name) == 6 && (name[0] == 'g' || name[0] == 'G') &&
        (name[4] == '.' || name[4] == '_') && name[5] >= '1' &&
        name[5] <= '5' && imap_strieq("gear", "gear")) {
        char g4[5];
        memcpy(g4, name, 4);
        g4[4] = '\0';
        if (imap_strieq(g4, "gear")) {
            e->gear = 4 + (name[5] - '1');
            return 0;
        }
    }
    if (imap_strieq(name, "tuner.up") || imap_strieq(name, "tuner_up")) {
        e->tuner = 0;
        return 0;
    }
    if (imap_strieq(name, "tuner.down") || imap_strieq(name, "tuner_down")) {
        e->tuner = 1;
        return 0;
    }
    return -1;
}

/* W159: Original-Controller-Taste als Quelle ("bi<N>" 0..38 oder
 * Klarname wie "chaff"). Rueckgabe bi-Index oder -1. */
static int imap_sbc_btn_parse(const char *name)
{
    int i;
    if ((name[0] == 'b' || name[0] == 'B') &&
        (name[1] == 'i' || name[1] == 'I')) {
        char *end = NULL;
        long v = strtol(name + 2, &end, 10);
        if (end && !*end && v >= 0 && v < 39) {
            return (int)v;
        }
        return -1;
    }
    for (i = 0; kBiAlias[i].n; i++) {
        if (imap_strieq(name, kBiAlias[i].n)) {
            return kBiAlias[i].bi;
        }
    }
    return -1;
}

/* W221 HOTAS: "JOY" / "JOY0".."JOY3" -> Slot, sonst -1. */
static int imap_joy_kind(const char *kind)
{
    if (!((kind[0] == 'J' || kind[0] == 'j') && (kind[1] == 'O' || kind[1] == 'o') &&
          (kind[2] == 'Y' || kind[2] == 'y')))
        return -1;
    if (!kind[3]) return 0;
    if (kind[3] >= '0' && kind[3] < '0' + IMAP_JOY_MAX && !kind[4]) return kind[3] - '0';
    return -1;
}

/* W221 HOTAS: digitaler JOY-Name ("B1".."B128", "POV1U".."POV4L" bzw.
 * "HAT1U", Achse "Z+"/"Z-"/"Z") -> Atom-Code, -1 = unbekannt. */
static int imap_joy_dig_code(int slot, const char *name)
{
    char nm[16];
    size_t L;
    int ax;
    if ((name[0] == 'B' || name[0] == 'b') && name[1] >= '0' && name[1] <= '9') {
        char *end = NULL;
        long v = strtol(name + 1, &end, 10);
        if (end && !*end && v >= 1 && v <= IJOY_BTNS)
            return IMAP_JOY_CODE(slot, 0, (int)v - 1, 0, 0);
        return -1;
    }
    if ((_strnicmp(name, "POV", 3) == 0 || _strnicmp(name, "HAT", 3) == 0) &&
        name[3] >= '1' && name[3] < '1' + IJOY_POVS && name[4] && !name[5]) {
        int d;
        switch (name[4]) {
        case 'U': case 'u': d = 0; break;
        case 'R': case 'r': d = 1; break;
        case 'D': case 'd': d = 2; break;
        case 'L': case 'l': d = 3; break;
        default: return -1;
        }
        return IMAP_JOY_CODE(slot, 1, (name[3] - '1') * 4 + d, 0, 0);
    }
    strncpy_s(nm, sizeof nm, name, _TRUNCATE);
    L = strlen(nm);
    if (L > 1 && nm[L - 1] == '-') {
        nm[L - 1] = '\0';
        ax = ijoy_axis_parse(nm);
        return ax < 0 ? -1 : IMAP_JOY_CODE(slot, 2, ax, 0, 25);
    }
    if (L > 1 && nm[L - 1] == '+') nm[L - 1] = '\0';
    ax = ijoy_axis_parse(nm);
    return ax < 0 ? -1 : IMAP_JOY_CODE(slot, 2, ax, 75, 100);
}

/* Ein Atom "KIND:NAME" parsen (digitaler Kontext: Tasten/Endlagen). */
static int imap_atom_parse_dig(const char *kind, const char *name,
                               imap_atom_t *a, int *has_pad, int *has_sbc)
{
    if (imap_strieq(kind, "KEY")) {
        int vk = imap_key_code(name);
        if (vk < 0) return -1;
        a->kind = IMAP_A_KEY;
        a->code = vk;
        return 0;
    }
    if (imap_strieq(kind, "MOUSE")) {
        a->kind = IMAP_A_MOUSEBTN;
        if (imap_strieq(name, "LEFT") || imap_strieq(name, "L")) {
            a->code = 0;
            return 0;
        }
        if (imap_strieq(name, "RIGHT") || imap_strieq(name, "R")) {
            a->code = 1;
            return 0;
        }
        if (imap_strieq(name, "MIDDLE") || imap_strieq(name, "M")) {
            a->code = 2;
            return 0;
        }
        if (imap_strieq(name, "X1")) { /* W110: Seitentasten */
            a->code = 3;
            return 0;
        }
        if (imap_strieq(name, "X2")) {
            a->code = 4;
            return 0;
        }
        { /* W260 MOUSE-WHEEL: Rasten als Impuls-Tasten (Code 5..8) */
            static const char *const wn[IMAP_WHEEL_N] = {
                "WHEEL_UP", "WHEEL_DOWN", "WHEEL_LEFT", "WHEEL_RIGHT"
            };
            int i;
            for (i = 0; i < IMAP_WHEEL_N; i++) {
                if (imap_strieq(name, wn[i])) {
                    a->code = IMAP_WHEEL_CODE0 + i;
                    return 0;
                }
            }
        }
        return -1;
    }
    if (imap_strieq(kind, "PAD")) {
        int is_dpad = 0, bit = imap_padbtn_code(name, &is_dpad);
        if (bit >= 0) {
            a->kind = is_dpad ? IMAP_A_PADDPAD : IMAP_A_PADBTN;
            a->code = bit;
            *has_pad = 1;
            return 0;
        }
        if (imap_strieq(name, "LT") || imap_strieq(name, "RT")) {
            a->kind = IMAP_A_PADTRIG;
            a->code = (name[0] == 'L' || name[0] == 'l') ? 0 : 1;
            *has_pad = 1;
            return 0;
        }
        return -1;
    }
    if (imap_strieq(kind, "SBC")) { /* W159: Original-Controller-Taste */
        int bi = imap_sbc_btn_parse(name);
        if (bi < 0) return -1;
        a->kind = IMAP_A_SBC;
        a->code = bi;
        *has_sbc = 1;
        return 0;
    }
    { /* W221 HOTAS: JOYn:<Taste/POV/Achsen-Zone> */
        int slot = imap_joy_kind(kind), code;
        if (slot < 0) return -1;
        code = imap_joy_dig_code(slot, name);
        if (code < 0) return -1;
        a->kind = IMAP_A_JOY;
        a->code = code;
        return 0;
    }
}

/* W226: Akkord-'+' suchen. Ein '+' direkt vor Ende, ':' oder '+' gehoert
 * zum Namen (JOY-Achse als Taste "JOY0:Z+", "JOY0:Z+:inv=1", Akkord
 * "JOY0:Z++JOY0:B1"); vorher wurde "JOY0:Z+" als leerer Akkord verworfen. */
static char *imap_chord_plus(char *s)
{
    char *p;
    for (p = strchr(s, '+'); p; p = strchr(p + 1, '+')) {
        if (p[1] && p[1] != ':' && p[1] != '+') return p;
    }
    return NULL;
}

/* Eine Alternative "SRC[+SRC][:param...]" an eine Bindung haengen. */
static int imap_bind_add(imap_bind_t *b, const char *text, int *has_pad,
                         int *has_sbc)
{
    char work[128], *plus, *params;
    imap_chord_t c;
    memset(&c, 0, sizeof c);
    strncpy_s(work, sizeof work, text, sizeof work - 1);
    plus = imap_chord_plus(work);
    params = NULL;
    if (plus) {
        /* Akkord: Parameter nur am zweiten Atom (in der Praxis ungenutzt). */
        char *p2 = strchr(plus + 1, ':');
        if (p2 && strchr(p2, '=')) {
            /* "A+B:cond=.." gehoert zur Alternative, nicht zu B. */
            *p2 = '\0';
            params = p2 + 1;
        }
        *plus = '\0';
    } else {
        /* Erstes ':' nach KIND:NAME trennt Parameter ab. */
        char *c1 = strchr(work, ':');
        if (c1) {
            char *c2 = strchr(c1 + 1, ':');
            if (c2) {
                *c2 = '\0';
                params = c2 + 1;
            }
        }
    }
    {
        char *k1 = work, *n1, *k2 = NULL, *n2 = NULL;
        n1 = strchr(k1, ':');
        if (!n1) return -1;
        *n1++ = '\0';
        if (imap_atom_parse_dig(k1, n1, &c.a, has_pad, has_sbc) != 0) return -1;
        if (plus) {
            k2 = plus + 1;
            n2 = strchr(k2, ':');
            if (!n2) return -1;
            *n2++ = '\0';
            if (imap_atom_parse_dig(k2, n2, &c.b, has_pad, has_sbc) != 0) return -1;
            c.chord = 1;
        }
    }
    if (params) {
        /* "p=v:p=v" */
        char *p = params;
        while (*p) {
            char *nx = strchr(p, ':');
            char *eq;
            if (nx) *nx++ = '\0';
            eq = strchr(p, '=');
            if (eq) {
                *eq++ = '\0';
                if (imap_strieq(p, "cond")) {
                    if (imap_strieq(eq, "SHIFT")) c.cond = 1;
                    else if (imap_strieq(eq, "!SHIFT") ||
                             imap_strieq(eq, "NOSHIFT")) c.cond = 2;
                    else return -1;
                } else if (imap_strieq(p, "zone")) {
                    /* W221 HOTAS: Achsen-Zone "lo-hi" (Prozent) */
                    imap_atom_t *za = c.chord ? &c.b : &c.a;
                    char *mi = strchr(eq, '-');
                    int lo, hi;
                    if (za->kind != IMAP_A_JOY || IMAP_JOY_TYP(za->code) != 2 || !mi)
                        return -1;
                    lo = atoi(eq);
                    hi = atoi(mi + 1);
                    if (lo < 0 || hi > 100 || lo >= hi) return -1;
                    za->code = IMAP_JOY_CODE(IMAP_JOY_SLOT(za->code), 2,
                                             IMAP_JOY_IDX(za->code), lo, hi) |
                               (za->code & IMAP_JOY_INVF);
                } else if (imap_strieq(p, "inv")) {
                    /* W226: Achsen-Zone bzw. Z+/Z- auf invertiertem Weg */
                    imap_atom_t *za = c.chord ? &c.b : &c.a;
                    if (za->kind != IMAP_A_JOY || IMAP_JOY_TYP(za->code) != 2)
                        return -1;
                    if (atoi(eq) != 0) za->code |= IMAP_JOY_INVF;
                    else za->code &= ~IMAP_JOY_INVF;
                } else {
                    return -1; /* unbekannter Param */
                }
            } else {
                return -1;
            }
            p = nx ? nx : "";
        }
    }
    if (b->n >= IMAP_MAX_ALT) return -2; /* voll */
    b->alt[b->n++] = c;
    return 0;
}

/* Analog-Alternative "PAD:SRC[:dz=..:curve=..:inv=..]" oder "MOUSE:X/Y[:mode=..]". */
/* W271: ":mode=position|rate" an Pad-/Joystick-Achsen (nur aim_x/aim_y
 * wirksam; auf anderen Achsen still ignoriert). 0 = ok, -1 = unbekannt. */
static int imap_amode_parse(const char *v, int *out)
{
    if (imap_strieq(v, "position") || imap_strieq(v, "pos")) {
        *out = IMAP_AMODE_POSITION;
        return 0;
    }
    if (imap_strieq(v, "rate") || imap_strieq(v, "relative") ||
        imap_strieq(v, "rel")) {
        *out = IMAP_AMODE_RATE;
        return 0;
    }
    if (imap_strieq(v, "global") || imap_strieq(v, "auto")) {
        *out = IMAP_AMODE_GLOBAL;
        return 0;
    }
    return -1;
}

static int imap_axis_add_analog(imap_axis_map_t *m, const char *text,
                                int *has_pad, int axis)
{
    int aim_axis = axis == IMAP_AX_AIM_X || axis == IMAP_AX_AIM_Y;
    char work[128], *c1, *c2, *params;
    strncpy_s(work, sizeof work, text, sizeof work - 1);
    c1 = strchr(work, ':');
    if (!c1) return -1;
    *c1++ = '\0';
    c2 = strchr(c1, ':');
    params = NULL;
    if (c2) {
        *c2++ = '\0';
        params = c2;
    }
    if (imap_strieq(work, "MOUSE")) {
        int accu = imap_strieq(c1, "X") ? 1 : imap_strieq(c1, "Y") ? 2 : 0;
        int mode = -2; /* ungesetzt */
        char *p;
        if (!accu) return -1;
        p = params;
        while (p && *p) {
            char *nx = strchr(p, ':');
            char *eq;
            if (nx) *nx++ = '\0';
            eq = strchr(p, '=');
            if (!eq) return -1;
            *eq++ = '\0';
            if (!imap_strieq(p, "mode")) return -1;
            if (imap_strieq(eq, "aim")) mode = 0;
            else if (imap_strieq(eq, "sight")) mode = 1;
            else if (imap_strieq(eq, "any")) mode = -1;
            else return -1;
            p = nx ? nx : "";
        }
        m->mouse = accu;
        m->mouse_sight = mode == -2 ? -1 : mode;
        return 0;
    }
    if (imap_joy_kind(work) >= 0) {
        /* W221 HOTAS: JOYn:<Achse>[:dz=..:curve=..:inv=..:sens=..:half=..] */
        int jslot = imap_joy_kind(work), ax = ijoy_axis_parse(c1), slot;
        imap_analog_t an;
        char *p;
        if (ax < 0) return -1; /* z. B. JOY0:B3 / Z+ -> digital */
        memset(&an, 0, sizeof an);
        an.src = IMAP_SRC_JOY + jslot * 8 + ax;
        an.curve = 1.0f;
        an.sens = 1.0f;
        p = params;
        while (p && *p) {
            char *nx = strchr(p, ':');
            char *eq;
            if (nx) *nx++ = '\0';
            eq = strchr(p, '=');
            if (!eq) return -1;
            *eq++ = '\0';
            if (imap_strieq(p, "dz")) {
                an.dz = (float)atof(eq);
                if (an.dz < 0 || an.dz > 0.9f) return -1;
            } else if (imap_strieq(p, "curve")) {
                an.curve = (float)atof(eq);
                if (an.curve < 0.5f || an.curve > 3.0f) return -1;
            } else if (imap_strieq(p, "sens")) {
                an.sens = (float)atof(eq);
                if (an.sens < 0.1f || an.sens > 4.0f) return -1;
            } else if (imap_strieq(p, "inv")) {
                an.inv = atoi(eq) != 0;
            } else if (imap_strieq(p, "half")) {
                an.half = atoi(eq) != 0;
            } else if (imap_strieq(p, "mode")) { /* W271 */
                int am;
                if (imap_amode_parse(eq, &am) != 0) return -1;
                if (aim_axis) an.amode = am;
            } else {
                return -1;
            }
            p = nx ? nx : "";
        }
        for (slot = 0; slot < 2; slot++) {
            if (m->pad[slot].src < 0) {
                m->pad[slot] = an;
                return 0;
            }
        }
        return -2;
    }
    if (imap_strieq(work, "PAD")) {
        int src = imap_analog_src(c1), slot;
        float dz = 0.0f, curve = 1.0f;
        int inv = 0, amode = IMAP_AMODE_GLOBAL;
        char *p;
        if (src < 0) return -1;
        p = params;
        while (p && *p) {
            char *nx = strchr(p, ':');
            char *eq;
            if (nx) *nx++ = '\0';
            eq = strchr(p, '=');
            if (!eq) return -1;
            *eq++ = '\0';
            if (imap_strieq(p, "dz")) {
                dz = (float)atof(eq);
                if (dz < 0 || dz >= 1) return -1;
            } else if (imap_strieq(p, "curve")) {
                curve = (float)atof(eq);
                if (curve < 0.5f || curve > 3.0f) return -1;
            } else if (imap_strieq(p, "inv")) {
                inv = atoi(eq) != 0;
            } else if (imap_strieq(p, "mode")) { /* W271 */
                int am;
                if (imap_amode_parse(eq, &am) != 0) return -1;
                if (aim_axis && src <= 3) amode = am; /* Trigger: nie */
            } else {
                return -1;
            }
            p = nx ? nx : "";
        }
        for (slot = 0; slot < 2; slot++) {
            if (m->pad[slot].src < 0) {
                m->pad[slot].src = src;
                m->pad[slot].dz = dz;
                m->pad[slot].curve = curve;
                m->pad[slot].inv = inv;
                m->pad[slot].sens = 1.0f; /* W221: nur JOY wertet aus */
                m->pad[slot].half = 0;
                m->pad[slot].amode = amode; /* W271 */
                *has_pad = 1;
                return 0;
            }
        }
        return -2;
    }
    return -1;
}

/* W221 HOTAS: Bitmaske der Slots, die das Profil per JOY-Quelle benutzt. */
static unsigned imap_bind_joy_used(const imap_bind_t *b)
{
    unsigned m = 0;
    int i;
    for (i = 0; i < b->n; i++) {
        if (b->alt[i].a.kind == IMAP_A_JOY) m |= 1u << IMAP_JOY_SLOT(b->alt[i].a.code);
        if (b->alt[i].chord && b->alt[i].b.kind == IMAP_A_JOY)
            m |= 1u << IMAP_JOY_SLOT(b->alt[i].b.code);
    }
    return m;
}

static unsigned imap_profile_joy_used(const imap_profile_t *p)
{
    unsigned m = 0;
    int i, k;
    for (i = 0; i < 39; i++) m |= imap_bind_joy_used(&p->btn[i]);
    for (i = 0; i < IMAP_AX_COUNT; i++) {
        m |= imap_bind_joy_used(&p->axis[i].neg) | imap_bind_joy_used(&p->axis[i].pos);
        for (k = 0; k < 2; k++) {
            if (p->axis[i].pad[k].src >= IMAP_SRC_JOY)
                m |= 1u << (((p->axis[i].pad[k].src - IMAP_SRC_JOY) >> 3) & 3);
        }
    }
    m |= imap_bind_joy_used(&p->gear_up) | imap_bind_joy_used(&p->gear_down);
    m |= imap_bind_joy_used(&p->tuner_up) | imap_bind_joy_used(&p->tuner_down);
    for (i = 0; i < 7; i++) m |= imap_bind_joy_used(&p->gear_direct[i]);
    m |= imap_bind_joy_used(&p->vr_recenter) | imap_bind_joy_used(&p->pause);
    m |= imap_bind_joy_used(&p->photo) | imap_bind_joy_used(&p->feedback_shot);
    m |= imap_bind_joy_used(&p->feedback_clip);
    m |= imap_bind_joy_used(&p->aim_center); /* W271 */
    m |= imap_bind_joy_used(&p->orig_view);  /* W283 */
    m |= imap_bind_joy_used(&p->quick_shot); /* W290 */
    m |= imap_bind_joy_used(&p->replay_exit); /* W299 */
    m |= imap_bind_joy_used(&p->net_hud);     /* W374 */
    m |= imap_bind_joy_used(&p->bot_menu);    /* W668 */
    m |= imap_bind_joy_used(&p->grain_gif);   /* W756 */
    for (i = 0; i < IMAP_LRP_N; i++) m |= imap_bind_joy_used(&p->lrp[i]); /* W457 */
    return m;
}

static void imap_profile_init(imap_profile_t *p, const char *name)
{
    int i, k;
    memset(p, 0, sizeof *p);
    strncpy_s(p->name, sizeof p->name, name ? name : "",
              sizeof p->name - 1);
    for (i = 0; i < IMAP_AX_COUNT; i++) {
        p->axis[i].mouse_sight = -1;
        for (k = 0; k < 2; k++) p->axis[i].pad[k].src = -1;
    }
}

int imap_profile_parse(const char *text, const char *name, imap_profile_t *out)
{
    char line[256];
    const char *r = text;
    imap_profile_init(out, name);
    while (*r) {
        const char *nl = strchr(r, '\n');
        size_t n = nl ? (size_t)(nl - r) : strlen(r);
        char *eq, *val, *alt, *ctx = NULL;
        imap_elem_t e;
        if (n >= sizeof line) n = sizeof line - 1;
        memcpy(line, r, n);
        line[n] = '\0';
        r = nl ? nl + 1 : r + n;
        /* Kommentar ab '#' (ganze Zeile oder inline). */
        {
            char *h = strchr(line, '#');
            if (h) *h = '\0';
        }
        imap_trim(line);
        if (!line[0] || line[0] == ';' || line[0] == '[') continue;
        eq = strchr(line, '=');
        if (!eq) continue; /* unbekannte Zeile: ignorieren */
        *eq = '\0';
        imap_trim(line);
        val = eq + 1;
        if ((line[0] == 'j' || line[0] == 'J') && imap_joy_kind(line) >= 0 &&
            line[3]) {
            /* W221 HOTAS: Geraete-Zuordnung "joyN = <Name|{GUID}>[@k]" */
            int js = imap_joy_kind(line);
            imap_trim(val);
            strncpy_s(out->joy_dev[js], sizeof out->joy_dev[js], val, _TRUNCATE);
            continue;
        }
        if (imap_strieq(line, "gear.hyst")) { /* W546 (#124): Hysterese der Gang-Zonen, 0..10 % */
            int h = atoi(val);
            out->gear_hyst = h < 0 ? 0 : h > 10 ? 10 : h;
            continue;
        }
        if (imap_strieq(line, "tog.state")) { /* W552 (#127): Kippschalter 1..5 als Schalter (Zustand) */
            const char *q;
            out->tog_state = 0; /* letzte Zeile gewinnt, leer = alle Taster */
            for (q = val; *q; q++) {
                if (*q >= '1' && *q <= '5') out->tog_state |= 1u << (*q - '1');
            }
            continue;
        }
        if (imap_strieq(line, "tog.pulse")) { /* W558: Kippschalter 1..5 ausdruecklich als Taster */
            const char *q;
            out->tog_pulse = 0; /* letzte Zeile gewinnt */
            for (q = val; *q; q++) {
                if (*q >= '1' && *q <= '5') out->tog_pulse |= 1u << (*q - '1');
            }
            continue;
        }
        if (imap_elem_parse(line, &e) != 0) continue; /* unbekannt: weiter */
        if (e.action == IMAP_ACT_ORIG_VIEW) { /* W283: letzte Zeile gewinnt, leer = aus */
            out->orig_view.n = 0;
            out->orig_view_set = 1;
        }
        if (e.action == IMAP_ACT_QUICK_SHOT) { /* W290: letzte Zeile gewinnt, leer = aus */
            out->quick_shot.n = 0;
            out->quick_shot_set = 1;
        }
        if (e.action == IMAP_ACT_REPLAY_EXIT) { /* W299: letzte Zeile gewinnt, leer = aus */
            out->replay_exit.n = 0;
            out->replay_exit_set = 1;
        }
        if (e.action == IMAP_ACT_NET_HUD) { /* W374: letzte Zeile gewinnt, leer = aus */
            out->net_hud.n = 0;
            out->net_hud_set = 1;
        }
        if (e.action == IMAP_ACT_GRAIN_GIF) { out->grain_gif.n = 0; } /* W756: letzte Zeile gewinnt, leer/fehlt = aus */
        if (e.action == IMAP_ACT_BOT_MENU) { /* W668: letzte Zeile gewinnt, leer = aus */
            out->bot_menu.n = 0;
            out->bot_menu_set = 1;
        }
        if (e.action == IMAP_ACT_MENU_BACK) { /* W438: letzte Zeile gewinnt, leer = aus */
            out->menu_back.n = 0;
            out->menu_back_set = 1;
        }
        if (e.action == IMAP_ACT_CHAT) { /* W437: letzte Zeile gewinnt, leer = aus */
            out->chat.n = 0;
            out->chat_set = 1;
        }
        if (e.action >= IMAP_ACT_LRP0 && e.action < IMAP_ACT_LRP0 + IMAP_LRP_N) { /* W457: letzte Zeile gewinnt */
            out->lrp[e.action - IMAP_ACT_LRP0].n = 0;
            out->lrp_set[e.action - IMAP_ACT_LRP0] = 1;
        }
        for (alt = strtok_s(val, ",", &ctx); alt;
             alt = strtok_s(NULL, ",", &ctx)) {
            int rc;
            imap_trim(alt);
            if (!alt[0]) continue;
            if (e.action == IMAP_ACT_VR_RECENTER) { /* W159 */
                rc = imap_bind_add(&out->vr_recenter, alt, &out->has_pad,
                                   &out->has_sbc);
            } else if (e.action == IMAP_ACT_PAUSE) { /* W188 */
                rc = imap_bind_add(&out->pause, alt, &out->has_pad,
                                   &out->has_sbc);
            } else if (e.action == IMAP_ACT_PHOTO) { /* W195 */
                rc = imap_bind_add(&out->photo, alt, &out->has_pad,
                                   &out->has_sbc);
            } else if (e.action == IMAP_ACT_FEEDBACK_SHOT) {
                rc = imap_bind_add(&out->feedback_shot, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_FEEDBACK_CLIP) {
                rc = imap_bind_add(&out->feedback_clip, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_AIM_CENTER) { /* W271 */
                rc = imap_bind_add(&out->aim_center, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_ORIG_VIEW) { /* W283 */
                rc = imap_bind_add(&out->orig_view, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_QUICK_SHOT) { /* W290 */
                rc = imap_bind_add(&out->quick_shot, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_REPLAY_EXIT) { /* W299 */
                rc = imap_bind_add(&out->replay_exit, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_NET_HUD) { /* W374 */
                rc = imap_bind_add(&out->net_hud, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_GRAIN_GIF) { /* W756 */
                rc = imap_bind_add(&out->grain_gif, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_BOT_MENU) { /* W668 */
                rc = imap_bind_add(&out->bot_menu, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_MENU_BACK) { /* W438 */
                rc = imap_bind_add(&out->menu_back, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action == IMAP_ACT_CHAT) { /* W437 */
                rc = imap_bind_add(&out->chat, alt, &out->has_pad, &out->has_sbc);
            } else if (e.action >= IMAP_ACT_LRP0 && e.action < IMAP_ACT_LRP0 + IMAP_LRP_N) { /* W457 */
                rc = imap_bind_add(&out->lrp[e.action - IMAP_ACT_LRP0], alt, &out->has_pad, &out->has_sbc);
            } else if (e.btn_i >= 0) {
                rc = imap_bind_add(&out->btn[e.btn_i], alt, &out->has_pad,
                                   &out->has_sbc);
            } else if (e.axis >= 0 && e.negpos == 0) {
                rc = imap_axis_add_analog(&out->axis[e.axis], alt,
                                          &out->has_pad, e.axis);
                if (rc != 0) {
                    /* Kein Analog-Atom (z. B. KEY:S auf Pedal):
                     * digitale Vollauslenkung. */
                    rc = imap_bind_add(&out->axis[e.axis].pos, alt,
                                       &out->has_pad, &out->has_sbc);
                }
            } else if (e.axis >= 0 && e.negpos == 1) {
                rc = imap_bind_add(&out->axis[e.axis].neg, alt,
                                   &out->has_pad, &out->has_sbc);
            } else if (e.axis >= 0) {
                rc = imap_bind_add(&out->axis[e.axis].pos, alt,
                                   &out->has_pad, &out->has_sbc);
            } else if (e.gear == 0) {
                rc = imap_bind_add(&out->gear_up, alt, &out->has_pad,
                                   &out->has_sbc);
            } else if (e.gear == 1) {
                rc = imap_bind_add(&out->gear_down, alt, &out->has_pad,
                                   &out->has_sbc);
            } else if (e.gear >= 2) {
                rc = imap_bind_add(&out->gear_direct[e.gear - 2], alt,
                                   &out->has_pad, &out->has_sbc);
            } else if (e.tuner == 0) {
                rc = imap_bind_add(&out->tuner_up, alt, &out->has_pad,
                                   &out->has_sbc);
            } else {
                rc = imap_bind_add(&out->tuner_down, alt, &out->has_pad,
                                   &out->has_sbc);
            }
            (void)rc; /* fehlerhafte Alternative: ignorieren */
        }
    }
    if (!out->quick_shot_set) { (void)imap_quick_shot_migrate(out); } /* W290: Uebergang alter Profile */
    if (!out->replay_exit_set) { /* W299: Profil ohne Zeile (aeltere eigene Profile) -> Standard */
        int dp = 0, ds = 0;
        out->replay_exit.n = 0;
        (void)imap_bind_add(&out->replay_exit, IMAP_REPLAY_EXIT_DEFAULT, &dp, &ds);
    }
    if (!out->net_hud_set) { /* W374: Profil ohne Zeile -> Standard F3 */
        int dp = 0, ds = 0;
        out->net_hud.n = 0;
        (void)imap_bind_add(&out->net_hud, IMAP_NET_HUD_DEFAULT, &dp, &ds);
    }
    if (!out->bot_menu_set) { /* W668: Profil ohne Zeile -> Standard Umschalt+F6 */
        int dp = 0, ds = 0;
        out->bot_menu.n = 0;
        (void)imap_bind_add(&out->bot_menu, IMAP_BOT_MENU_DEFAULT, &dp, &ds);
    }
    if (!out->menu_back_set) { /* W438: Profil ohne Zeile -> BACKSPACE (wie bisher), INSERT wenn START dort liegt */
        int dp = 0, ds = 0, vks[8], mods[8], n, i, back_start = 0;
        n = imap_bind_key_combos(&out->btn[6], vks, mods, 8);
        for (i = 0; i < n; i++) {
            if (vks[i] == VK_BACK && mods[i] == 0) back_start = 1;
        }
        out->menu_back.n = 0;
        (void)imap_bind_add(&out->menu_back, back_start ? IMAP_MENU_BACK_ALT : IMAP_MENU_BACK_DEFAULT, &dp, &ds);
    }
    if (!out->chat_set) { /* W437: Profil ohne Zeile -> ENTER, ausser eine Spieltaste nutzt ENTER (z. B. START) */
        int dp = 0, ds = 0, vks[8], mods[8], n, i, b, used = 0;
        for (b = 0; b < (int)(sizeof out->btn / sizeof out->btn[0]) && !used; b++) {
            n = imap_bind_key_combos(&out->btn[b], vks, mods, 8);
            for (i = 0; i < n; i++) {
                if (vks[i] == VK_RETURN && mods[i] == 0) used = 1;
            }
        }
        out->chat.n = 0;
        if (!used) (void)imap_bind_add(&out->chat, IMAP_CHAT_DEFAULT, &dp, &ds);
    }
    { /* W457: Replay-Aktionen ohne Zeile -> Standard */
        int li;
        for (li = 0; li < IMAP_LRP_N; li++) {
            int dp = 0, ds = 0;
            if (out->lrp_set[li]) continue;
            out->lrp[li].n = 0;
            (void)imap_bind_add(&out->lrp[li], kLrpDefaults[li], &dp, &ds);
        }
    }
    out->joy_used = imap_profile_joy_used(out);
    return 0;
}

/* W438 CTRL-RESET-040: Tastatur-Bindung gedrueckt? (einfache Tasten und Zusatz+Taste wie im Fenster) */
static int imap_lpad_down(const imap_bind_t *b, imap_key_fn key, void *ctx)
{
    int vks[8], mods[8], n = imap_bind_key_combos(b, vks, mods, 8), i;
    for (i = 0; i < n; i++) {
        if (!key(vks[i], ctx)) continue;
        if ((mods[i] & 1) && !key(VK_SHIFT, ctx)) continue;
        if ((mods[i] & 2) && !key(VK_CONTROL, ctx)) continue;
        if ((mods[i] & 4) && !key(VK_MENU, ctx)) continue;
        return 1;
    }
    return 0;
}

/* W438 CTRL-RESET-040: Tasten des LoC-Menue-Pads (Beschreibung s. input_map.h). */
unsigned imap_loc_pad_bits(const imap_profile_t *prof, imap_key_fn key, void *ctx)
{
    unsigned r = 0;
    if (!key) return 0;
    if (!prof) return 0; /* W636: kein Profil geladen -> nichts gedrueckt */
    if (imap_lpad_down(&prof->btn[6], key, ctx)) r |= IMAP_LPAD_START;
    if (imap_lpad_down(&prof->btn[0], key, ctx)) r |= IMAP_LPAD_A;
    if (imap_lpad_down(&prof->menu_back, key, ctx)) r |= IMAP_LPAD_B;
    return r;
}

/* W290 QUICK-SHOT: Uebergang (Beschreibung s. input_map.h). */
int imap_quick_shot_migrate(imap_profile_t *prof)
{
    int vks[8], mods[8], n, i, f12 = 0;
    int dummy_pad = 0, dummy_sbc = 0;
    if (prof->quick_shot_set) return 0;
    prof->quick_shot.n = 0;
    if (prof->photo.n == 1 && !prof->photo.alt[0].chord && !prof->photo.alt[0].cond &&
        prof->photo.alt[0].a.kind == IMAP_A_KEY && prof->photo.alt[0].a.code == VK_F12) {
        prof->photo.n = 0;
        (void)imap_bind_add(&prof->photo, "KEY:SHIFT+KEY:F12", &dummy_pad, &dummy_sbc);
        (void)imap_bind_add(&prof->quick_shot, "KEY:F12", &dummy_pad, &dummy_sbc);
        return 1;
    }
    n = imap_bind_key_combos(&prof->photo, vks, mods, 8);
    for (i = 0; i < n; i++) {
        if (vks[i] == VK_F12 && mods[i] == 0) f12 = 1;
    }
    if (!f12) (void)imap_bind_add(&prof->quick_shot, "KEY:F12", &dummy_pad, &dummy_sbc);
    return 0;
}

/* Eingebaute Profile = exakt die Inhalte von profiles/*.ini (Selbsttest
 * prueft Datei == eingebaut). */
static const char kBuiltinKeyboard[] =
    "# keyboard_default - heutige feste Belegung (hooks_input.c), exakt.\n"
    "bi0 = KEY:SPACE, MOUSE:LEFT\n"
    "bi1 = KEY:F, MOUSE:RIGHT\n"
    "bi2 = KEY:L, MOUSE:MIDDLE\n"
    "bi3 = KEY:SHIFT+KEY:DELETE\n" /* W403: Eject, Akkord gegen Versehen (Strg = Pedal) */
    "bi4 = KEY:H\n"
    "bi5 = KEY:I\n"
    "bi6 = KEY:ENTER\n"
    "bi8 = KEY:M\n"
    "bi9 = KEY:TAB\n"
    "bi11 = KEY:Z\n"
    "bi12 = KEY:X\n"
    "bi13 = KEY:V\n"
    "bi18 = KEY:C\n"
    "bi20 = KEY:O\n"
    "bi21 = KEY:N\n"
    "bi27 = KEY:R\n"
    "aim_x.neg = KEY:LEFT:cond=!SHIFT\n"
    "aim_x.pos = KEY:RIGHT:cond=!SHIFT\n"
    "aim_x = MOUSE:X:mode=aim\n"
    "aim_y.neg = KEY:UP:cond=!SHIFT\n"
    "aim_y.pos = KEY:DOWN:cond=!SHIFT\n"
    "aim_y = MOUSE:Y:mode=aim\n"
    "rot.neg = KEY:A\n"
    "rot.pos = KEY:D\n"
    "sight_x.neg = KEY:LEFT\n"
    "sight_x.pos = KEY:RIGHT\n"
    "sight_x = MOUSE:X:mode=sight\n"
    "sight_y.neg = KEY:UP\n"
    "sight_y.pos = KEY:DOWN\n"
    "sight_y = MOUSE:Y:mode=sight\n"
    "pedal_l = KEY:LCTRL, MOUSE:X1, MOUSE:X2\n"
    "pedal_m = KEY:S\n"
    "pedal_r = KEY:W\n"
    "gear.up = KEY:E\n"
    "gear.down = KEY:Q\n"
    "tuner.up = KEY:T\n"
    "tuner.down = KEY:G\n"
    "[vr]\n"
    "vr_recenter = KEY:F8\n"
    "[client]\n"
    "pause = KEY:PAUSE\n"
    "feedback_shot = KEY:F11\n"
    "feedback_clip = KEY:F9\n"
    "photo = KEY:SHIFT+KEY:F12\n"
    "quick_shot = KEY:F12\n"
    "orig_view = KEY:SHIFT+KEY:F8\n"
    "replay_exit = KEY:BACKSPACE\n"
    "net_hud = KEY:F3\n"
    "bot_menu = KEY:SHIFT+KEY:F6\n"; /* W283; W290 photo/quick_shot; W299 replay_exit; W374 net_hud; W668 bot_menu */

static const char kBuiltinXbox[] =
    "# xbox_pad_default - Xbox-Gamepad + Tastatur parallel (OR / Max-Abs).\n"
    "# Tasten: volle keyboard_default-Belegung, dazu Pad (s. EINGABE.md).\n"
    "bi0 = KEY:SPACE, MOUSE:LEFT, PAD:RB\n"
    "bi1 = KEY:F, MOUSE:RIGHT, PAD:B\n"
    "bi2 = KEY:L, MOUSE:MIDDLE, PAD:LB\n"
    "bi3 = KEY:SHIFT+KEY:DELETE, PAD:BACK+PAD:Y\n"
    "bi4 = KEY:H, PAD:BACK+PAD:X\n"
    "bi5 = KEY:I, PAD:BACK+PAD:A\n"
    "bi6 = KEY:ENTER, PAD:START\n"
    "bi8 = KEY:M\n"
    "bi9 = KEY:TAB\n"
    "bi10 = PAD:DL, PAD:DR\n"
    "bi11 = KEY:Z\n"
    "bi12 = KEY:X\n"
    "bi13 = KEY:V\n"
    "bi16 = PAD:BACK+PAD:START\n"
    "bi17 = PAD:L3\n"
    "bi18 = KEY:C, PAD:A\n"
    "bi20 = KEY:O, PAD:BACK+PAD:B\n"
    "bi21 = KEY:N, PAD:BACK+PAD:L3\n"
    "bi25 = PAD:Y\n"
    "bi26 = PAD:X\n"
    "bi27 = KEY:R, PAD:LB+PAD:RB\n"
    "bi33 = PAD:R3\n"
    "bi34 = PAD:BACK+PAD:DL\n"
    "bi35 = PAD:BACK+PAD:DR\n"
    "bi36 = PAD:BACK+PAD:DU\n"
    "bi37 = PAD:BACK+PAD:DD\n"
    "bi38 = PAD:BACK+PAD:R3\n"
    "aim_x.neg = KEY:LEFT:cond=!SHIFT\n"
    "aim_x.pos = KEY:RIGHT:cond=!SHIFT\n"
    "aim_x = MOUSE:X:mode=aim, PAD:LX:dz=0.15:curve=1.5\n"
    "aim_y.neg = KEY:UP:cond=!SHIFT\n"
    "aim_y.pos = KEY:DOWN:cond=!SHIFT\n"
    "aim_y = MOUSE:Y:mode=aim, PAD:LY:dz=0.15:curve=1.5:inv=1\n"
    "rot.neg = KEY:A\n"
    "rot.pos = KEY:D\n"
    "rot = PAD:RX:dz=0.12:curve=1.3\n"
    "sight_x.neg = KEY:LEFT\n"
    "sight_x.pos = KEY:RIGHT\n"
    "sight_x = MOUSE:X:mode=sight, PAD:RX:dz=0.12:curve=1.3\n"
    "sight_y.neg = KEY:UP\n"
    "sight_y.pos = KEY:DOWN\n"
    "sight_y = MOUSE:Y:mode=sight, PAD:RY:dz=0.12:curve=1.3:inv=1\n"
    "pedal_l = KEY:LCTRL, MOUSE:X1, MOUSE:X2, PAD:BACK+PAD:LT\n"
    "pedal_m = KEY:S, PAD:LT:dz=0.05\n"
    "pedal_r = KEY:W, PAD:RT:dz=0.05\n"
    "gear.up = KEY:E, PAD:BACK+PAD:RB\n"
    "gear.down = KEY:Q, PAD:BACK+PAD:LB\n"
    "tuner.up = KEY:T, PAD:DU\n"
    "tuner.down = KEY:G, PAD:DD\n"
    "[vr]\n"
    "vr_recenter = KEY:F8\n"
    "[client]\n"
    "pause = KEY:PAUSE\n"
    "feedback_shot = KEY:F11\n"
    "feedback_clip = KEY:F9\n"
    "photo = KEY:SHIFT+KEY:F12\n"
    "quick_shot = KEY:F12\n"
    "orig_view = KEY:SHIFT+KEY:F8\n"
    "replay_exit = KEY:BACKSPACE\n"
    "net_hud = KEY:F3\n"
    "bot_menu = KEY:SHIFT+KEY:F6\n"; /* W283; W290 photo/quick_shot; W299 replay_exit; W374 net_hud; W668 bot_menu */

int imap_profile_builtin(const char *name, imap_profile_t *out)
{
    if (imap_strieq(name, "keyboard_default"))
        return imap_profile_parse(kBuiltinKeyboard, name, out);
    if (imap_strieq(name, "xbox_pad_default"))
        return imap_profile_parse(kBuiltinXbox, name, out);
    return -1;
}

/* Datei einlesen (ganz, max 64 KB). */
static char *imap_read_file(const char *path)
{
    FILE *f;
    long n;
    char *buf;
    size_t got;
    if (fopen_s(&f, path, "rb") != 0 || !f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > 65536) {
        fclose(f);
        return NULL;
    }
    buf = (char *)malloc((size_t)n + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = '\0';
    return buf;
}

int imap_profile_load(const char *name_or_path, imap_profile_t *out)
{
    char path[512];
    char *text;
    int is_path;
    size_t i;
    /* Direkter Pfad? (Trennzeichen oder .ini-Endung) */
    is_path = 0;
    for (i = 0; name_or_path[i]; i++) {
        if (name_or_path[i] == '/' || name_or_path[i] == '\\')
            is_path = 1;
    }
    if (!is_path) {
        size_t n = strlen(name_or_path);
        if (n > 4 && imap_strieq(name_or_path + n - 4, ".ini"))
            is_path = 1;
    }
    if (is_path) {
        text = imap_read_file(name_or_path);
        if (!text) {
            /* Bekannter Name als Pfad (z. B. mit .ini-Suffix)?
             * -> eingebauter Fallback statt Fehler. */
            const char *b = name_or_path, *s;
            char base[64];
            size_t n;
            for (s = name_or_path; *s; s++) {
                if (*s == '/' || *s == '\\') b = s + 1;
            }
            strncpy_s(base, sizeof base, b, sizeof base - 1);
            n = strlen(base);
            if (n > 4 && imap_strieq(base + n - 4, ".ini"))
                base[n - 4] = '\0';
            return imap_profile_builtin(base, out) == 0 ? 1 : -1;
        }
        imap_profile_parse(text, name_or_path, out);
        free(text);
        return 0;
    }
    /* profiles/<name>.ini: erst CWD, dann Exe-Ordner. */
    _snprintf_s(path, sizeof path, _TRUNCATE, "profiles/%s.ini", name_or_path);
    text = imap_read_file(path);
    if (!text) {
        char exe[384], *sep;
        if (GetModuleFileNameA(NULL, exe, sizeof exe) &&
            ((sep = strrchr(exe, '\\')) != NULL ||
             (sep = strrchr(exe, '/')) != NULL)) {
            *sep = '\0';
            _snprintf_s(path, sizeof path, _TRUNCATE, "%s/profiles/%s.ini",
                        exe, name_or_path);
            text = imap_read_file(path);
        }
    }
    if (text) {
        imap_profile_parse(text, name_or_path, out);
        free(text);
        return 0;
    }
    /* Fallback: eingebaut (bitgenau, auch ohne Datei). */
    return imap_profile_builtin(name_or_path, out) == 0 ? 1 : -1;
}

static int imap_bind_equal(const imap_bind_t *a, const imap_bind_t *b)
{
    int i;
    if (a->n != b->n) return 1;
    for (i = 0; i < a->n; i++) {
        const imap_chord_t *x = &a->alt[i], *y = &b->alt[i];
        if (x->chord != y->chord || x->cond != y->cond) return 1;
        if (x->a.kind != y->a.kind || x->a.code != y->a.code) return 1;
        if (x->chord &&
            (x->b.kind != y->b.kind || x->b.code != y->b.code))
            return 1;
    }
    return 0;
}

static int imap_axis_equal(const imap_axis_map_t *a, const imap_axis_map_t *b)
{
    int i;
    if (imap_bind_equal(&a->neg, &b->neg)) return 1;
    if (imap_bind_equal(&a->pos, &b->pos)) return 1;
    if (a->mouse != b->mouse || a->mouse_sight != b->mouse_sight) return 1;
    for (i = 0; i < 2; i++) {
        if (a->pad[i].src != b->pad[i].src) return 1;
        if (a->pad[i].src < 0) continue;
        if (a->pad[i].dz != b->pad[i].dz) return 1;
        if (a->pad[i].curve != b->pad[i].curve) return 1;
        if (a->pad[i].inv != b->pad[i].inv) return 1;
        if (a->pad[i].amode != b->pad[i].amode) return 1; /* W271 */
        if (a->pad[i].src >= IMAP_SRC_JOY && /* W221 */
            (a->pad[i].sens != b->pad[i].sens || a->pad[i].half != b->pad[i].half))
            return 1;
    }
    return 0;
}

int imap_profile_equal(const imap_profile_t *a, const imap_profile_t *b)
{
    int i;
    for (i = 0; i < 39; i++) {
        if (imap_bind_equal(&a->btn[i], &b->btn[i])) return 1;
    }
    for (i = 0; i < IMAP_AX_COUNT; i++) {
        if (imap_axis_equal(&a->axis[i], &b->axis[i])) return 1;
    }
    if (imap_bind_equal(&a->gear_up, &b->gear_up)) return 1;
    if (imap_bind_equal(&a->gear_down, &b->gear_down)) return 1;
    if (imap_bind_equal(&a->tuner_up, &b->tuner_up)) return 1;
    if (imap_bind_equal(&a->tuner_down, &b->tuner_down)) return 1;
    for (i = 0; i < 7; i++) {
        if (imap_bind_equal(&a->gear_direct[i], &b->gear_direct[i]))
            return 1;
    }
    if (imap_bind_equal(&a->vr_recenter, &b->vr_recenter)) return 1; /* W159 */
    if (imap_bind_equal(&a->pause, &b->pause)) return 1; /* W188 */
    if (imap_bind_equal(&a->feedback_shot, &b->feedback_shot)) return 1;
    if (imap_bind_equal(&a->feedback_clip, &b->feedback_clip)) return 1;
    if (imap_bind_equal(&a->photo, &b->photo)) return 1; /* W195 */
    if (imap_bind_equal(&a->aim_center, &b->aim_center)) return 1; /* W271 */
    if (imap_bind_equal(&a->orig_view, &b->orig_view)) return 1; /* W283 */
    if (imap_bind_equal(&a->quick_shot, &b->quick_shot)) return 1; /* W290 */
    if (a->quick_shot_set != b->quick_shot_set) return 1;
    if (imap_bind_equal(&a->replay_exit, &b->replay_exit)) return 1; /* W299 */
    if (a->replay_exit_set != b->replay_exit_set) return 1;
    if (a->gear_hyst != b->gear_hyst) return 1; /* W546 (#124) */
    if (a->tog_state != b->tog_state) return 1; /* W552 (#127) */
    if (a->tog_pulse != b->tog_pulse) return 1; /* W558 */
    if (imap_bind_equal(&a->net_hud, &b->net_hud)) return 1; /* W374 */
    if (a->net_hud_set != b->net_hud_set) return 1;
    if (imap_bind_equal(&a->bot_menu, &b->bot_menu)) return 1; /* W668 */
    if (a->bot_menu_set != b->bot_menu_set) return 1;
    if (imap_bind_equal(&a->grain_gif, &b->grain_gif)) return 1; /* W756 */
    if (imap_bind_equal(&a->menu_back, &b->menu_back)) return 1; /* W438 */
    if (a->menu_back_set != b->menu_back_set) return 1;
    if (imap_bind_equal(&a->chat, &b->chat)) return 1; /* W437 */
    if (a->chat_set != b->chat_set) return 1;
    { /* W457 */
        int li;
        for (li = 0; li < IMAP_LRP_N; li++) {
            if (imap_bind_equal(&a->lrp[li], &b->lrp[li])) return 1;
            if (a->lrp_set[li] != b->lrp_set[li]) return 1;
        }
    }
    if (a->orig_view_set != b->orig_view_set) return 1;
    if (a->has_pad != b->has_pad) return 1;
    if (a->has_sbc != b->has_sbc) return 1; /* W159 */
    if (a->joy_used != b->joy_used) return 1; /* W221 */
    for (i = 0; i < IMAP_JOY_MAX; i++) {
        if (strcmp(a->joy_dev[i], b->joy_dev[i]) != 0) return 1;
    }
    return 0;
}

/* ---- Gamepad-Poll (XInput dynamisch, kein Treiber noetig) ---- */

#pragma pack(push, 1)
typedef struct {
    uint16_t wButtons;
    uint8_t bLeftTrigger, bRightTrigger;
    int16_t sThumbLX, sThumbLY, sThumbRX, sThumbRY;
} imap_xi_gamepad_t;

typedef struct {
    uint32_t dwPacketNumber;
    imap_xi_gamepad_t Gamepad;
} imap_xi_state_t;
#pragma pack(pop)

typedef uint32_t(WINAPI *imap_xinput_get_state_fn)(uint32_t, imap_xi_state_t *);

static imap_xinput_get_state_fn g_xgs;
static int g_xgs_tried;
static unsigned g_pad_frame = 0xFFFFFFFFu;
static imap_pad_state_t g_pad_cache;
static int g_pad_cached_present;
static volatile LONG g_pad_port = -1; /* W634: Port des letzten erfolgreichen Polls (imap_pad_peek) */

int imap_pad_poll(unsigned frame, imap_pad_state_t *out)
{
    uint32_t port;
    if (!g_xgs_tried) {
        static const char *dlls[] = {
            "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll", NULL
        };
        int i;
        g_xgs_tried = 1;
        for (i = 0; dlls[i]; i++) {
            HMODULE m = LoadLibraryA(dlls[i]);
            if (m) {
                g_xgs = (imap_xinput_get_state_fn)(void *)GetProcAddress(
                    m, "XInputGetState");
                if (g_xgs) break;
                FreeLibrary(m);
            }
        }
    }
    if (frame == g_pad_frame) {
        if (g_pad_cached_present && out) *out = g_pad_cache;
        return g_pad_cached_present;
    }
    g_pad_frame = frame;
    g_pad_cached_present = 0;
    if (g_xgs) {
        for (port = 0; port < 4; port++) {
            imap_xi_state_t xis;
            memset(&xis, 0, sizeof xis);
            if (g_xgs(port, &xis) == 0 /* ERROR_SUCCESS */) {
                g_pad_cache.buttons = xis.Gamepad.wButtons;
                g_pad_cache.lt = xis.Gamepad.bLeftTrigger;
                g_pad_cache.rt = xis.Gamepad.bRightTrigger;
                g_pad_cache.lx = xis.Gamepad.sThumbLX;
                g_pad_cache.ly = xis.Gamepad.sThumbLY;
                g_pad_cache.rx = xis.Gamepad.sThumbRX;
                g_pad_cache.ry = xis.Gamepad.sThumbRY;
                g_pad_cached_present = 1;
                if (g_pad_port != (LONG)port) InterlockedExchange(&g_pad_port, (LONG)port); /* W634: imap_pad_peek */
                break;
            }
        }
    }
    if (g_pad_cached_present && out) *out = g_pad_cache;
    return g_pad_cached_present;
}

/* W634: s. input_map.h. Nur der Port des letzten erfolgreichen Polls (XInput fragt getrennte Ports teuer ab), Cache des
 * Spiel-Threads bleibt unberuehrt. */
int imap_pad_peek(imap_pad_state_t *out)
{
    imap_xi_state_t xis;
    LONG port = g_pad_port;
    imap_xinput_get_state_fn f = g_xgs;
    if (!f || port < 0 || port > 3 || !out) return 0;
    memset(&xis, 0, sizeof xis);
    if (f((uint32_t)port, &xis) != 0) return 0;
    out->buttons = xis.Gamepad.wButtons;
    out->lt = xis.Gamepad.bLeftTrigger;
    out->rt = xis.Gamepad.bRightTrigger;
    out->lx = xis.Gamepad.sThumbLX;
    out->ly = xis.Gamepad.sThumbLY;
    out->rx = xis.Gamepad.sThumbRX;
    out->ry = xis.Gamepad.sThumbRY;
    return 1;
}

/* ---- W128: Achsen-Arbitrierung SBC gegen Maus (s. input_map.h) ---- */
void imap_arb_axes(imap_arb_t *a, const imap_arb_in_t *in, int out[IMAP_ARB_N])
{
    int i;
    if (!a || !in || !out) {
        return;
    }
    if (!a->init) {
        for (i = 0; i < IMAP_ARB_N; i++) {
            a->sbc_owns[i] = 0;
            a->sbc_ref[i] = in->sbc_center[i];
            a->sbc_last[i] = in->sbc[i];
            a->m_last[i] = in->mpos[i];
            a->m_move[i] = 0.0f;
        }
        a->init = 1;
    }
    for (i = 0; i < IMAP_ARB_N; i++) {
        float dm = fabsf(in->mpos[i] - a->m_last[i]);
        int sbc = in->sbc[i];
        a->m_last[i] = in->mpos[i];
        if (!(in->mouse_src & (1u << i))) {
            /* Tastatur/Pfeile/keine Maus: alte Regel (W75) */
            out[i] = (in->cur[i] == in->idle[i] && sbc != in->sbc_center[i])
                         ? sbc : in->cur[i];
            continue;
        }
        if (!a->sbc_owns[i]) {
            if (abs(sbc - a->sbc_ref[i]) > in->dead) {
                a->sbc_owns[i] = 1;
                a->sbc_last[i] = sbc;
                a->m_move[i] = 0.0f;
            }
        } else {
            if (abs(sbc - a->sbc_last[i]) > in->dead) {
                a->sbc_last[i] = sbc; /* Hebel aktiv: Maus-Zittern zaehlt nicht */
                a->m_move[i] = 0.0f;
            } else {
                a->m_move[i] += dm;
                if (a->m_move[i] >= in->wake) {
                    a->sbc_owns[i] = 0;
                    a->sbc_ref[i] = sbc;
                    a->m_move[i] = 0.0f;
                }
            }
        }
        out[i] = a->sbc_owns[i] ? sbc : in->cur[i];
    }
}

/* ---- W236 AIM-ASSIST (s. input_map.h) ---- */
static float imap_clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* Sicht-Soll einer Achse: Arm a, Sicht v (beide im selben Vorzeichen),
 * lock = Sicht folgt dem Arm ganz, sonst nur ueber den Rand edge hinaus. */
static float imap_assist_target(float a, float v, int lock, float edge,
                                float vmax)
{
    float vd = v, rel = a - v;
    if (lock) vd = a;
    else if (rel > edge) vd = a - edge;
    else if (rel < -edge) vd = a + edge;
    return imap_clampf(vd, -vmax, vmax);
}

/* Wirksamer Sichthebel-Wert fuer die gewuenschte Aenderung du (Einheiten
 * kv): gerundet; in der Spiel-Totzone (|q| <= dz) entweder der kleinste
 * wirksame Schritt (ab halbem Schritt) oder 0 - Restfehler <= halber
 * Schritt, kein Grenzzyklus. */
static long imap_assist_q(float du, int dz)
{
    long q = lroundf(du);
    if (dz > 0 && labs(q) <= dz)
        q = (2.0f * fabsf(du) >= (float)(dz + 1)) ? (du < 0 ? -(dz + 1) : dz + 1) : 0;
    if (q > 127) q = 127;
    if (q < -127) q = -127;
    return q;
}

int imap_aim_assist(imap_block_t *blk, int mode, const imap_assist_in_t *in)
{
    int mask = 0;
    if ((mode != 1 && mode != 2) || !in || !(in->kv > 1e-7f)) return 0;
    if (blk->sight_x == 0 && in->sx != 0.0f) {
        int ax = blk->aiming_x;
        int nx = ax >= 0x80 ? ax - 0x80 : ax - 0x7F; /* Totzone 0x7F/0x80 */
        float t = (float)nx * in->sx;
        float a = in->arm_x + in->arm_kx * (t - in->arm_x); /* Arm am Frameende */
        int lock = mode == 2 && (in->lock_axes & 1u);
        float vd = imap_assist_target(a, in->vyaw, lock, in->edge_x,
                                      in->yaw_max);
        /* vyaw' = vyaw - sight_x * kv */
        long q = imap_assist_q((in->vyaw - vd) / in->kv, in->dz);
        if (q) {
            blk->sight_x = (int8_t)q;
            mask |= 1;
        }
    }
    if (blk->sight_y == in->pit_bias && in->sy != 0.0f && in->pit_dir && in->pit_rel) { /* W754: Ruhe = pit_bias */
        int ay = blk->aiming_y;
        int ny = ay <= 0x7F ? 0x7F - ay : 0x80 - ay; /* Hebel 0x00-Seite = + */
        float t = (float)ny * in->sy;
        float b = in->arm_y + in->arm_ky * (t - in->arm_y);
        float w = (float)in->pit_rel * in->vpit;
        int lock = mode == 2 && (in->lock_axes & 2u);
        float wd = imap_assist_target(b, w, lock, in->edge_y, in->pit_max);
        /* vpit' = vpit + pit_dir * e_y * kv, sight_y = e_y + pit_bias */
        float dv = (float)in->pit_rel * wd - in->vpit;
        long e = imap_assist_q(dv / ((float)in->pit_dir * in->kv), in->dz);
        if (e) {
            long q = e + in->pit_bias;
            if (q > 127) q = 127;
            if (q < -127) q = -127;
            blk->sight_y = (int8_t)q;
            mask |= 2;
        }
    }
    return mask;
}

void imap_autogear_defaults(imap_autogear_cfg_t *c)
{
    c->min_hold = 45;
    c->win = 15;
    c->plat_pct = 3.0f;
    c->v_min = 0.05f;
    c->v_stop = 0.02f;
    c->down_pct = 70.0f;
    c->rev_delay = 10;
    c->pedal_on = 0x40;
}

int imap_autogear_step(imap_autogear_t *ag, const imap_autogear_cfg_t *c,
                       imap_block_t *blk, uint8_t *gear_st, float v,
                       unsigned frame)
{
    int g = blk->gear, gas, brk, newf, win;
    unsigned since;
    if (g < 7 || g > 13) g = 8;
    if (!ag->init) {
        memset(ag, 0, sizeof *ag);
        ag->init = 1;
        ag->last_frame = frame - 1u;
        ag->shift_frame = frame;
    }
    gas = blk->pedal_r >= c->pedal_on;
    brk = blk->pedal_m >= c->pedal_on;
    newf = frame != ag->last_frame;
    if (newf) {
        ag->last_frame = frame;
        ag->hist[ag->nhist & 31u] = v;
        ag->nhist++;
    }
    since = frame - ag->shift_frame;
    win = c->win < 1 ? 1 : (c->win > 31 ? 31 : c->win);
#define AG_SHIFT(ng) do { g = (ng); ag->shift_frame = frame; ag->shifts++; \
                          ag->nhist = 0; } while (0)
    if (g == 7) {
        /* Rueckwaerts: Gas (vorwaerts gewollt) bremst bis zum Stillstand */
        if (gas && !brk && v > -c->v_stop) {
            AG_SHIFT(9);
        } else {
            uint8_t pr = blk->pedal_r, pm = blk->pedal_m;
            blk->pedal_r = pm; /* Bremse = Gas rueckwaerts */
            blk->pedal_m = pr; /* Gas = Bremse */
        }
    } else {
        if (brk && !gas && fabsf(v) < c->v_stop) {
            if (!ag->brake_since) ag->brake_since = frame ? frame : 1u;
            if ((int)(frame - ag->brake_since) >= c->rev_delay) {
                AG_SHIFT(7);
                ag->brake_since = 0;
                blk->pedal_r = blk->pedal_m;
                blk->pedal_m = 0;
            }
        } else {
            ag->brake_since = 0;
        }
        if (g == 8 && gas && !brk) {
            AG_SHIFT(9);
        } else if (g >= 9 && newf && since >= (unsigned)c->min_hold) {
            if (g > 9 && fabsf(v) < c->v_stop) {
                AG_SHIFT(9); /* Stillstand: wieder anfahren im 1. Gang */
            } else if (g > 9 && ag->vtop[g - 1] > 0.0f &&
                       v < ag->vtop[g - 1] * c->down_pct / 100.0f) {
                AG_SHIFT(g - 1);
            } else if (g < 13 && gas && !brk && v > c->v_min &&
                       ag->nhist > (unsigned)win) {
                float old = ag->hist[(ag->nhist - 1u - (unsigned)win) & 31u];
                int slow = ag->vtop[g] > 0.0f && v < ag->vtop[g] * 0.8f;
                if (v - old < v * c->plat_pct / 100.0f && !slow) {
                    if (v > ag->vtop[g]) ag->vtop[g] = v;
                    AG_SHIFT(g + 1);
                }
            }
        }
    }
#undef AG_SHIFT
    blk->gear = (uint8_t)g;
    if (gear_st) *gear_st = (uint8_t)g;
    return g;
}

void imap_autogear_defaults_loc(imap_autogear_cfg_t *c)
{
    imap_autogear_defaults(c);
    c->min_hold = LOC_AG_NLONG; /* 2,25 s: Fahr-Mittel nach dem Wechsel neu gefuellt (SB 45 Bilder = 1,5 s) */
    c->win = 30;                /* Plateau ueber 1,5 s */
    c->rev_delay = 6;           /* 0,3 s Bremse im Stand bis R (+ kurzes Mittel) */
    c->v_min = LOC_AG_VMIN;
    c->v_stop = LOC_AG_VSTOP;
}

void imap_agvel_push(imap_agvel_t *vl, float x, float z, float hy, unsigned step, float jump)
{
    unsigned df, k;
    float dx, dz, d;
    if (vl->have && step == vl->lstep) return; /* gleicher Schritt */
    if (!vl->have) {
        vl->have = 1;
        vl->n = 0;
        vl->lx = x;
        vl->lz = z;
        vl->lstep = step;
        return;
    }
    df = step - vl->lstep;
    dx = x - vl->lx;
    dz = z - vl->lz;
    vl->lx = x;
    vl->lz = z;
    vl->lstep = step;
    if (df > 30u || dx * dx + dz * dz > jump * jump * (float)(df * df)) {
        vl->n = 0; /* Neustart/Eject/Teleport: Verlauf neu ab dieser Lage */
        return;
    }
    d = sqrtf(dx * dx + dz * dz);
    if (dx * sinf(hy) + dz * cosf(hy) < 0.0f) d = -d;
    d /= (float)df;
    for (k = 0; k < df; k++) { /* fehlende Schritte mit dem Mittel auffuellen */
        vl->d[vl->n & 127u] = d;
        vl->n++;
    }
}

float imap_agvel_avg(const imap_agvel_t *vl, int nwin)
{
    unsigned m, k;
    float s = 0.0f;
    if (nwin < 1) nwin = 1;
    if (nwin > 128) nwin = 128;
    m = vl->n < (unsigned)nwin ? vl->n : (unsigned)nwin;
    if (!m) return 0.0f;
    for (k = 0; k < m; k++) s += vl->d[(vl->n - 1u - k) & 127u];
    return s / (float)nwin; /* vor Verlauf-Beginn = Stillstand (Missionsbeginn, nach Sprung): steigt von 0 an */
}

int imap_agvel_loc_plateau(const imap_agvel_t *vl, unsigned since_shift)
{
    unsigned k;
    float now = 0.0f, prev = 0.0f;
    if (vl->n < 2u * LOC_AG_NLONG || since_shift < 2u * LOC_AG_NLONG) return 0; /* beide Mittel im aktuellen Gang */
    for (k = 0; k < LOC_AG_NLONG; k++) {
        now += vl->d[(vl->n - 1u - k) & 127u];
        prev += vl->d[(vl->n - 1u - LOC_AG_NLONG - k) & 127u];
    }
    return now - prev < now * LOC_AG_PLAT_PCT / 100.0f;
}

float imap_agvel_loc_v(const imap_agvel_t *vl, const imap_block_t *blk, int pedal_on)
{
    int gas = blk->pedal_r >= pedal_on, brk = blk->pedal_m >= pedal_on;
    int braking = blk->gear == 7 ? (gas && !brk) : (brk && !gas);
    return imap_agvel_avg(vl, braking ? LOC_AG_NSHORT : LOC_AG_NLONG);
}
