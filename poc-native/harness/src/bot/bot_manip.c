/* bot_manip.c - W890 BOT-CTC-GRAB (GitHub #264): den Container mit dem Manipulator greifen, wie ein Spieler.
 *
 * Spielregeln (w245_decall, KENTEUSH29 §5, Labor W890 cal1-cal6):
 *  - Knopf 23 schaltet den Manipulatorbetrieb um (VT+0x94 Bit 15), der Arm faehrt aus (VT+0x1B8: 1 faehrt aus, 2 draussen).
 *  - Im Betrieb fuehrt FUN_0008E800 den Arm: der Armwinkel VT+0x1D4 folgt Rumpf- und Arm-Nick (VT+0x5B8 + VT+0x364, 1 Grad je Tick), die
 *    Reichweite VT+0x200 waechst mit dem Winkel; eine Sonde von der Schulter zum Handziel meldet ein getroffenes Objekt (VT+0x1C0) und setzt die
 *    Greif-Anzeige VT+0x98 Bit 20 (Objekt in Reichweite) bzw. Bit 21 (greifbar). VTs sind 18-26 m hoch: das Handziel liegt 15-26 m vor dem VT,
 *    ein Container am Boden (~4 m ueber dem VT-Bezugspunkt) braucht einen Winkel um 0,45 rad (Labor cal6, VT-Typ 0: Anzeige bei 0,40-0,50 rad
 *    und 21-24 m Abstand).
 *  - Der Knopf Fire (Satz-Bit 5 = Pad 8, FUN_0001B870; Flanke, FUN_000B4410: Arm draussen, Greifer-Automat VT+0x1BC = 0) startet den Griff
 *    (FUN_0008EEE0); ein getroffener Container macht den VT zum Traeger (FUN_00017E00, VT+0xA0 Bit 18/17). Ein Griff waehrend des Tragens legt
 *    ihn ab - Fire bleibt im Betrieb daher gesperrt (die Nebenwaffe feuert im Betrieb ohnehin nicht); Main Weapon (Pad 9) feuert weiter.
 *
 * Der Bot bedient nur Knoepfe, Fahrt und Zielarm (bot_cmd) und liest nur Spielzustand (Lage, Container, VT-Flags, Armwinkel, Anzeige).
 * Ablauf wie ein Spieler: Holer (bot_ctc.c) nahe am gegnerischen Container -> Betrieb an -> Arm auf den Winkel fuer die Containerhoehe ->
 * langsam auf den Container zu, bis die Anzeige "greifbar" leuchtet -> anhalten, Fire. Ohne Anzeige: zurueck an den Anfang, Winkel versetzt,
 * neuer Durchgang. Traeger: Betrieb bleibt an. Sonst: Betrieb aus.
 */
#include "bot_internal.h"
#include <math.h>
#include <string.h>

#define MP_R 60.0          /* Greif-Anfahrt ab diesem Abstand (m, eben) zum Container */
#define MP_ON_R 120.0      /* Betrieb ab diesem Abstand einschalten (Arm faehrt ~1 s aus) */
#define MP_H0 15.0         /* Handziel-Hoehe ueber dem VT-Bezugspunkt bei Winkel 0 (m, Labor cal6) */
#define MP_HK 23.0         /* ... sinkt um MP_HK m je rad Armwinkel */
#define MP_F0 15.0         /* Handziel voraus bei Winkel 0 (m) */
#define MP_FK 19.0         /* ... waechst um MP_FK m je rad */
#define MP_SPAN 9.0        /* Suchdurchgang: von Handziel-Abstand + MP_SPAN bis - MP_SPAN */
#define MP_CREEP 1.5       /* Schleichtempo im Suchdurchgang (m/s) */
#define MP_COOL 30         /* Ticks nach einem Umschaltdruck */
#define MP_STILL_N 12      /* Griff bei Anzeige erst nach so vielen Ticks im Stand (Labor g4: Griffe direkt beim Aufleuchten gingen ins Leere) */
#define MP_HOLD 40         /* nach einer Anzeige so viele Ticks halten (g6_C0V5L: Anzeige flackert, Stop-and-go ohne Griff) */
#define MP_TRIES 3         /* Fehlgriffe an einer Stelle, danach neuer Durchgang */
#define MP_STILL 0.3       /* Stand: Bodentempo unter diesem Wert (m/s) */
#define MP_STALL 60        /* Suchdurchgang endet nach so vielen Ticks ohne Fahrt (Container hinter Bebauung, Labor g5_C0V5L) */

static int mp_carrying(const bot_ctx *c)
{
    return (c->w->valid & BOT_W_VTS) && c->w->vt[c->s->platz].carrying != 0;
}

/* gegnerischer Container, den ich als Holer greifen soll (Index), sonst -1; r = Suchradius */
static int mp_target(const bot_ctx *c, double r)
{
    const bot_world *w = c->w;
    int k;
    if (!c->own->manip_ok || !(c->s->prof.feat & BOT_F_GRAB) || mp_carrying(c)) return -1;
    if (c->s->ctc_role != BOT_CTC_FETCH || c->s->ctc_hold || !bot_ctc_active(c)) return -1;
    for (k = 0; k < w->n_containers && k < BOT_MAX_CONTAINERS; k++) {
        const bot_container *ct = &w->container[k];
        if (ct->side == c->s->side || ct->carrier >= 0) continue;
        if (dist2d(w->vt[c->s->platz].pos, ct->pos) < r) return k;
    }
    return -1;
}

/* Armwinkel fuer die Containerhoehe dy (Container - VT), je Suchdurchgang versetzt (0, +, -, ++, --) */
static double mp_ang(const bot_state *s, double dy)
{
    static const double off[5] = { 0.0, 0.07, -0.07, 0.14, -0.14 };
    return bclamp((MP_H0 - dy) / MP_HK + off[s->mp_miss % 5], 0.08, 0.7);
}

/* Fahrt und Zielarm fuer den Griff (nach der Feuerwahl, vor dem Fahrer) */
void bot_manip_update(bot_ctx *c)
{
    bot_state *s = c->s;
    int k = mp_target(c, MP_R);
    const bot_container *ct;
    bot_vec3 me;
    double d, br, ang, hand, d_far, d_near;
    s->mp_cont = mp_target(c, MP_ON_R) + 1;
    s->mp_still_n = k >= 0 && c->speed < MP_STILL ? s->mp_still_n + 1 : 0;
    if (k >= 0 && (c->own->manip_lamp & 2) && !s->mp_back) s->mp_lamp_t = (int)c->tick;
    if (k < 0) { s->mp_miss = 0; s->mp_back = 0; s->mp_stall = 0; s->mp_lamp_t = 0; s->mp_tries = 0; return; }
    if (s->mp_tries >= MP_TRIES && c->own->grip == 0) { s->mp_tries = 0; s->mp_lamp_t = 0; s->mp_back = 1; s->mp_miss++; } /* Stelle aufgeben */
    ct = &c->w->container[k];
    me = c->w->vt[s->platz].pos;
    d = dist2d(me, ct->pos);
    br = bearing(me, ct->pos);
    s->ctr.mp_ticks++;
    ang = mp_ang(s, ct->pos.y - me.y);
    hand = MP_F0 + MP_FK * ang;
    d_far = hand + MP_SPAN;
    d_near = bmax(hand - MP_SPAN, 6.0);
    c->want_heading = br;
    c->want_face = br;
    c->dodge = 0;
    c->nav_exact = 0;
    /* Arm: Soll-Nick so, dass der Armwinkel (folgt Rumpf- + Arm-Nick) den Sollwinkel erreicht */
    c->aim_valid = 1;
    c->aim_yaw = br;
    c->aim_true = br;
    c->aim_pitch = c->own->aim_pitch - (ang - c->own->manip_ang);
    c->fire_main = 0; /* Hauptwaffe zeigt auf den Boden */
    c->fire_sub = 0;
    c->want_lock = 0; /* ein Lock fuehrt den Arm zum Ziel (S78F: Arm 85 Grad seitlich) - bot_manip_cmd loest ihn */
    c->want_scope = 0;
    if (c->own->grip != 0 || (!s->mp_back && s->mp_lamp_t > 0 && c->tick - s->mp_lamp_t < MP_HOLD)) { /* Griff laeuft bzw. Anzeige: stehen, Rumpf und Arm halten
                                                                                        * (g5_C0V5L: Drehen im Griff nahm der Hand das Ziel) */
        c->want_speed = 0.0;
        c->want_face = 99.0;
        c->aim_yaw = c->aim_true = c->own->aim_yaw;
        c->aim_pitch = c->own->aim_pitch;
        s->mp_stall = 0;
        return;
    }
    if (!c->own->manip_on || c->own->arm != 2 || fabs(ang - c->own->manip_ang) > 0.08) { /* Arm noch nicht bereit: vor dem Suchbereich warten */
        c->want_speed = fabs(d - d_far) < 1.0 ? 0.0 : bclamp(0.5 * (d - d_far), -3.0, 5.0);
        return;
    }
    if (s->mp_back) { /* zurueck an den Anfang des Suchbereichs */
        s->mp_stall = c->speed < MP_STILL ? s->mp_stall + 1 : 0;
        if (d >= d_far - 0.5 || s->mp_stall > MP_STALL) { s->mp_back = 0; s->mp_stall = 0; }
        c->want_speed = -2.5;
        return;
    }
    if (d > d_far + 2.0) { c->want_speed = bclamp(0.4 * (d - d_far), 1.5, 5.0); return; }
    s->mp_stall = c->speed < MP_STILL ? s->mp_stall + 1 : 0;
    if (d < d_near || s->mp_stall > MP_STALL) { s->mp_back = 1; s->mp_miss++; s->mp_stall = 0; s->mp_tries = 0; c->want_speed = 0.0; return; } /* Durchgang ohne Anzeige */
    c->want_speed = MP_CREEP;
}

static int mp_press(bot_cmd *out, const bot_cmd *last, int bit)
{
    if (bot_cmd_button(last, bit)) return 0; /* Flanke: einen Tick loslassen */
    bot_cmd_set_button(out, bit, 1);
    return 1;
}

/* Knoepfe (nach Waffen/Munition): Betrieb umschalten, Fire im Betrieb nur fuer den Griff */
void bot_manip_cmd(bot_ctx *c, bot_cmd *out)
{
    bot_state *s = c->s;
    const bot_own *o = c->own;
    int want_on;
    if (!o->manip_ok || !(s->prof.feat & BOT_F_GRAB)) return;
    if (s->mp_cool > 0) s->mp_cool--;
    want_on = s->mp_cont > 0 || mp_carrying(c);
    if (o->manip_on || want_on) bot_cmd_set_button(out, BOT_BTN_FIRE_SUB, 0); /* im Betrieb bedient Fire den Greifer */
    if (want_on != (o->manip_on != 0)) {
        if (s->mp_cool == 0 && o->grip == 0 && mp_press(out, &s->last_cmd, BOT_BTN_MANIP)) {
            s->mp_cool = MP_COOL;
            s->ctr.mp_toggle++;
        }
        return;
    }
    if (mp_target(c, MP_R) >= 0 && (c->w->valid & BOT_W_OWN_LOCK) && o->lock_target >= 0 && s->mp_cool == 0 &&
        mp_press(out, &s->last_cmd, BOT_BTN_LOCK)) { /* Lock loesen (Knopf = Umschalter), sonst bleibt der Arm am Ziel */
        s->mp_cool = 8;
        return;
    }
    if (mp_target(c, MP_R) >= 0 && o->manip_on && o->arm == 2 && o->grip == 0 && !s->mp_back && (o->manip_lamp & 2) && s->mp_still_n >= MP_STILL_N &&
        c->tick - s->mp_fire_t > 10 && mp_press(out, &s->last_cmd, BOT_BTN_FIRE_SUB)) {
        s->mp_fire_t = (int)c->tick;
        s->mp_tries++;
        s->ctr.mp_try++;
    }
}
