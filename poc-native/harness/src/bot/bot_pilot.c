/* bot_pilot.c - W661 BOT-AI: Fahrer. Setzt Absicht in den 14-Byte-Satz um.
 *  - Startsequenz als Automat (KENTEUSH29 §4): Luke -> Zuendung -> Schalter erst nach Stadium 1 hoch (ein schon
 *    hoher Schalter erst runter) -> Start nur, wenn alle fuenf Pegel ueber der Schwelle liegen. Schalter bleiben die
 *    ganze Partie oben (Sauerstoff-Falle).
 *  - Gang/Gas/Bremse und Drehhebel aus Wunschrichtung/-geschwindigkeit (bot_vehicle_model).
 *  - Lock-On zuerst (Spiel fuehrt die Waffe), eigenes Zielen ueber den Zielhebel nur ohne Lock (Nachbildung des
 *    Waffenarm-Gesetzes aus loc_aim_law.h: Soll = Hebel * k, Annaeherung mit Ratenbegrenzung).
 *  - Waffenwahl per Vorwahl-Druecken, Abzug halten (Spiel regelt die Kadenz), Zielfernrohr, Chaff. */
#include "bot_internal.h"

/* Druck als Flanke: war das Bit im letzten Satz gesetzt, wird diesmal losgelassen. 1 = gedrueckt. */
static int press(const bot_ctx *c, bot_cmd *out, int bit)
{
    if (bot_cmd_button(&c->s->last_cmd, bit)) { bot_cmd_set_button(out, bit, 0); return 0; }
    bot_cmd_set_button(out, bit, 1);
    return 1;
}

enum { SP_INIT, SP_HATCH, SP_HATCH_WAIT, SP_IGN, SP_IGN_WAIT, SP_SWITCH, SP_SW_WAIT, SP_START, SP_RUN };

void bot_pilot_switches(const bot_ctx *c, bot_cmd *out)
{
    int k;
    const bot_cockpit *ck = &c->own->cockpit;
    int have = (c->w->valid & BOT_W_COCKPIT) != 0;
    if (c->s->start_phase < SP_SWITCH) return;
    for (k = 0; k < 5; k++) {
        int up = 1;
        if (have && ck->sw[k] == BOT_SW_NEED_DOWN) up = 0; /* erst runter */
        bot_cmd_set_button(out, bot_switch_bits[k], up);
    }
}

/* 1 = Cockpit laeuft (Fahren erlaubt) */
int bot_pilot_startup(bot_ctx *c, bot_cmd *out)
{
    bot_state *s = c->s;
    const bot_cockpit *ck = &c->own->cockpit;
    int k, all;
    if (!(c->w->valid & BOT_W_COCKPIT) || ck->running) {
        if (s->start_phase != SP_RUN) { s->run_since = (int)c->tick; s->run_x = c->own->pos.x; s->run_z = c->own->pos.z; s->first_contact = -1; s->yield_sum = 0; s->avoid_hold = 0; s->base_seen = 0; s->cohes_ticks = 0; s->leash = 1.0; s->stuck_life = 0; s->eject_until = 0; s->mar_path = 0.0; } /* W663, W690, W696, W691, W732 */
        s->start_phase = SP_RUN;
        bot_pilot_switches(c, out);
        return 1;
    }
    if (s->start_phase == SP_RUN) s->start_phase = SP_START; /* Cockpit faellt zurueck -> neu starten */
    /* W662: neuer VT nach Abschuss (Conquest) bzw. Cockpit ganz zurueck: Startsequenz von vorn */
    if (s->start_phase > SP_HATCH_WAIT && ck->stage < 0 && ck->stage_req < 0) { s->start_phase = SP_HATCH; s->start_wait = 0; }
    else if (s->start_phase > SP_IGN_WAIT && ck->stage == 0) { s->start_phase = SP_IGN; s->start_wait = 0; }
    s->start_wait++;
    switch (s->start_phase) {
    case SP_INIT:
        if (s->start_wait >= 2) { s->start_phase = SP_HATCH; s->start_wait = 0; }
        break;
    case SP_HATCH:
        if (ck->stage >= 0) { s->start_phase = SP_IGN; s->start_wait = 0; break; }
        if (ck->stage_req == -1 && ck->stage == -1) {
            bot_cmd_set_button(out, BOT_BTN_HATCH, 1);
            if (s->start_wait >= c->m->vm.hatch_ticks) { s->start_phase = SP_HATCH_WAIT; s->start_wait = 0; }
        }
        break;
    case SP_HATCH_WAIT:
        if (ck->stage >= 0) { s->start_phase = SP_IGN; s->start_wait = 0; }
        else if (s->start_wait > 220) { s->start_phase = SP_HATCH; s->start_wait = 0; }
        break;
    case SP_IGN:
        bot_cmd_set_button(out, BOT_BTN_IGNITION, 1);
        if (s->start_wait >= 2) { s->start_phase = SP_IGN_WAIT; s->start_wait = 0; }
        break;
    case SP_IGN_WAIT:
        if (ck->stage >= 1) { s->start_phase = SP_SWITCH; s->start_wait = 0; }
        else if (s->start_wait > 160) { s->start_phase = SP_IGN; s->start_wait = 0; }
        break;
    case SP_SWITCH:
        for (all = 1, k = 0; k < 5; k++) if (ck->sw[k] != BOT_SW_UP) all = 0;
        if (all) { s->start_phase = SP_SW_WAIT; s->start_wait = 0; }
        break;
    case SP_SW_WAIT:
        if (ck->stage >= 2) { s->start_phase = SP_START; s->start_wait = 0; }
        else if (s->start_wait > 260) { s->start_phase = SP_SWITCH; s->start_wait = 0; }
        break;
    case SP_START:
        /* Start nur, wenn alle Pegel ueber der Schwelle liegen (sonst faellt der Automat zurueck) */
        for (all = 1, k = 0; k < 5; k++) if (ck->level[k] <= ck->level_threshold) all = 0;
        if (all && s->start_wait > 1) { press(c, out, BOT_BTN_START); }
        break;
    default:
        break;
    }
    bot_pilot_switches(c, out);
    return 0;
}

/* W685: groesste Reichweite der Direktwaffen mit Munition (Marschfahrt: fern vom Gefecht) */
double bot_direct_rmax(const bot_ctx *c)
{
    double r = 0.0;
    int k;
    for (k = 0; k < BOT_WSLOTS; k++) {
        const bot_wslot *sl = &c->own->slot[k];
        const bot_weapon_caps *wc;
        if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || bot_slot_rounds(sl, c->m) <= 0) continue;
        wc = &c->m->wcaps[sl->weapon];
        if (wc->usable && !wc->indirect && wc->r_max > r) r = wc->r_max;
    }
    return r > 0.0 ? r : 400.0;
}

/* W702 Gleichgewicht (Spiel, Laeufe R2-R4 W702): voller Drehhebel bei hohem Tempo setzt die Lampe BLNC (VT+0x98 Bit 22), kurz danach
 * kippt der VT (Bit 6) und stuerzt - 15-18 s bewegungsunfaehig, im Gefecht ein stehendes Ziel. Ein Fahrer nimmt bei Fahrt den Hebel
 * zurueck und bremst vor engen Kurven. L(v) = erlaubter Hebelanteil: 1 bis bal_v0, linear auf bal_lever_hi bei bal_v1. */
double bot_bal_lever(const bot_vehicle_model *vm, double v)
{
    if (vm->bal_v1 <= vm->bal_v0) return 1.0;
    v = fabs(v);
    if (v <= vm->bal_v0) return 1.0;
    if (v >= vm->bal_v1) return vm->bal_lever_hi;
    return 1.0 - (1.0 - vm->bal_lever_hi) * (v - vm->bal_v0) / (vm->bal_v1 - vm->bal_v0);
}

double bot_bal_speed(const bot_vehicle_model *vm, double k)
{
    double a;
    if (vm->bal_v1 <= vm->bal_v0 || k <= vm->bal_v0) return k;
    if (k * vm->bal_lever_hi >= vm->bal_v1) return k * vm->bal_lever_hi;
    a = (1.0 - vm->bal_lever_hi) / (vm->bal_v1 - vm->bal_v0); /* v = k (1 - a (v - v0)) */
    return k * (1.0 + a * vm->bal_v0) / (1.0 + k * a);
}

/* W734 Schaltfolge nach Tempo (vm->gear_stage, LoC): Gang, den das jetzige Tempo erlaubt (hoechstens want_g). Spitze(g) = gear_speed x v_max.
 * Hoch in g+1 ab stage_up x Spitze(g) (mehrere Stufen, wenn schon schnell; 5. Gang ab g5_up x v_max) oder wenn g ausgefahren ist: Tempo
 * (geglaettet ~1 s, der Gang-Rhythmus schwankt +-10 % im 2-s-Takt) stieg in 1,5 s um weniger als 0,4 m/s, mindestens 0,5 x Spitze(g) - die
 * Schaetzung v_max (Nennwert x 1,85) liegt fuer manche VTs ueber der echten Spitze, VT 14/23 kamen im 4. Gang (23-27 m/s) nie an
 * 0,48 x v_max = 28 m/s (Anfahrprobe W734, Marsch "Beschleunigen" 38-42 % der Ticks, W732). Zurueck sofort unter stage_down x Spitze(g-1).
 * Liegt das Tempo 3 s nach dem Hochschalten in den 5. Gang bzw. nach "ausgefahren" 2,5 m/s tiefer (der Gang zieht dort nicht), zurueck; dieser
 * Gang erst wieder 2 m/s schneller (je Leben). Mindestens 1 s je Gang beim Hochschalten (Gangwechsel kosten im Spiel Tempo, W662). */
/* W814 Zugpruefung auf der Anfahrt (Merkmal BOT_F_GEARPULL, LOC_BOT_AI §45): der Gang, in den der VT hochgeschaltet hat, muss ziehen. Die
 * Fortbewegung des Spiels ist animationsgetrieben - ein zu hoher Gang aus zu niedrigem Tempo kriecht (Anfahrprobe W734, Gangprobe W732: VT 5 im
 * 4. Gang 6-14 m/s, im 5. aus 11,8 m/s -> 9,7; VT 0 im 5. aus ~9 m/s). W734 nahm ein Hochschalten nur in den 5. Gang bzw. nach "ausgefahren" und
 * nur bei 2,5 m/s Verlust zurueck; ein kriechender Gang verliert kaum, er gewinnt nur nichts (Spur W814: VT 5 68 s im 4. Gang bei 11-14 m/s,
 * VT 0 im 5. bei ~10 m/s, VT 14/23 20-28 s im 4. bei 12-15 m/s). Wie ein Fahrer, der hoert, dass der Gang nicht zieht: nach PULL_TICKS muss das
 * Tempo um PULL_GAIN ueber dem Schalttempo liegen, sonst zurueck (der kleinere Gang zieht bis zu seiner Spitze) und dieser Gang erst wieder
 * 2 m/s schneller (gs_fail, wie W734). Nur auf der Anfahrt (kein Ziel bzw. weiter als 1,3 x Reichweite der Direktwaffen, wie der 5. Gang) -
 * die Gangwahl im Gefecht bleibt (W806). Stufe (bot_pull_level): Ass/Godlike ab dem 3. Gang, Veteran nur der 5. Gang (grob), Rekrut nicht
 * (hoechstens 3. Gang, Stufenmerkmal). Nur Spieltempo und eigener Gang, keine Zufallszahl. */
#define PULL_TICKS 60
#define PULL_GAIN 1.0
int bot_pull_level(const bot_ctx *c)
{
    const bot_profile *p = &c->s->prof;
    if (!(p->feat & BOT_F_GEARPULL) || p->model < 1) return 0;
    if (c->has_target && c->tdist <= 1.3 * bot_direct_rmax(c)) return 0;
    return p->model >= 2 ? 3 : 5; /* kleinster gepruefter Gang */
}

static int stage_gear(bot_ctx *c, double spd, int want_g)
{
    bot_state *s = c->s;
    const bot_vehicle_model *vm = &c->m->vm;
    double vmax = c->me->v_max, rise;
    int g = s->last_gear, k, pull = bot_pull_level(c);
    if (s->gs_life != s->life_t0 || c->tick - s->gs_tick > 10 || c->tick < s->gs_tick) { /* neues Leben oder Luecke: neu aufsetzen */
        if (s->gs_life != s->life_t0)
            for (k = 0; k < 6; k++) s->gs_fail[k] = s->gs_in[k] = 0.0;
        s->gs_life = s->life_t0;
        s->gs_ema = spd;
        for (k = 0; k < 4; k++) s->gs_ring[k] = spd;
        s->gs_since = (int)c->tick;
        s->gs_up_g = 0;
    }
    s->gs_tick = (int)c->tick;
    s->gs_ema += (spd - s->gs_ema) * 0.05;
    if (c->tick % 10 == 0) { s->gs_ri = (s->gs_ri + 1) & 3; s->gs_ring[s->gs_ri] = s->gs_ema; }
    rise = s->gs_ema - s->gs_ring[(s->gs_ri + 1) & 3]; /* ueber 30-40 Ticks */
    if (g < 1 || g > 5) g = 1;
    if (g > want_g) g = want_g;
    /* zurueckgenommenes Hochschalten (nur in den 5. Gang bzw. nach "ausgefahren" - dort ist offen, ob der Gang bei diesem Tempo zieht): Tempo
     * 3 s danach um 2,5 m/s niedriger. Erst nach 3 s pruefen - der Gangwechsel und der Gang-Rhythmus druecken das Tempo kurz (Turnier M0 w734e:
     * mit Pruefung ab dem ersten Tick sperrte ein kurzer Einbruch nach 1 -> 2 den 2. Gang fuers ganze Leben, Marsch 40 % im 1. Gang) */
    if (s->gs_up_g && c->tick - s->gs_up_tick >= 60) {
        if (s->gs_up_g == g && g > 1 && s->gs_ema < s->gs_up_v - 2.5) {
            s->gs_fail[g] = s->gs_up_v;
            s->gs_up_g = 0;
            s->gs_since = (int)c->tick;
            return g - 1;
        }
        /* W814 Zugpruefung: der Gang gewann nichts (kriecht) */
        if (s->gs_up_g == g && s->gs_up_pull && pull && g >= pull && c->tick - s->gs_up_tick >= PULL_TICKS) {
            s->ctr.ap_pull_n++;
            /* nur zurueck, wenn der kleinere Gang noch Luft hat (Tempo unter stage_up x seiner Spitze) - sonst bremste die Ruecknahme (Gangprobe W732:
             * VT 0 im 3. bei 10,7 m/s, Spitze des 2. ~7 m/s) und die Wiederholung kaeme nie (2 m/s ueber dem Schalttempo) */
            if (s->gs_ema < s->gs_up_v + PULL_GAIN && s->gs_ema < vm->stage_up * vm->gear_speed[g] * vmax) {
                s->ctr.ap_pull_back++;
                s->gs_fail[g] = s->gs_up_v;
                s->gs_up_g = 0;
                s->gs_since = (int)c->tick;
                return g - 1;
            }
        }
        s->gs_up_g = 0;
    }
    /* zurueck: unter stage_down x Spitze des kleineren Gangs - hoechstens so viel wie beim Hochschalten in diesen Gang (gs_in / stage_up): nach
     * "ausgefahren" liegt das Tempo unter der geschaetzten Spitze (TC0 VT 23: 3. Gang aus bei 13-14 m/s, Schaetzung 26 m/s, zurueck unter 15,8
     * holte ihn sofort wieder in den 3.) */
    while (g > 1 && s->gs_ema < vm->stage_down * bmin(vm->gear_speed[g] * vmax, s->gs_in[g] > 0.0 ? s->gs_in[g] / vm->stage_up : 1e9)) g--;
    if (g != s->last_gear && g < s->last_gear) { s->gs_since = (int)c->tick; s->gs_up_g = 0; return g; }
    if (g < want_g && c->tick - s->gs_since >= 20) {
        int g0 = g, stall = 0;
        while (g < want_g && s->gs_ema >= (g < 4 ? vm->stage_up * vm->gear_speed[g + 1] * vmax : vm->g5_up * vmax) &&
               s->gs_ema >= s->gs_fail[g + 1] + (s->gs_fail[g + 1] > 0.0 ? 2.0 : 0.0))
            g++;
        if (g == g0 && c->tick - s->gs_since >= 30 && rise < 0.4 && s->gs_ema >= 0.5 * vm->gear_speed[g + 1] * vmax &&
            s->gs_ema >= s->gs_fail[g + 1] + (s->gs_fail[g + 1] > 0.0 ? 2.0 : 0.0))
            g++, stall = 1; /* ausgefahren */
        if (g != g0) {
            int q;
            for (q = g0 + 1; q <= g; q++) s->gs_in[q] = s->gs_ema;
            s->gs_since = (int)c->tick;
            s->gs_up_pull = pull && g >= pull; /* W814 Zugpruefung */
            if (g == 5 || stall || s->gs_up_pull) { s->gs_up_g = g; s->gs_up_v = s->gs_ema; s->gs_up_tick = (int)c->tick; } else s->gs_up_g = 0;
        }
    }
    return g;
}

void bot_pilot_drive(bot_ctx *c, bot_cmd *out)
{
    const bot_vehicle_model *vm = &c->m->vm;
    const bot_profile *p = &c->s->prof;
    double v = c->want_speed, e, rate, lever, vmax = c->me->v_max, gs;
    int g, gear = 0, thr = 0, brake = 0, maxg = iclamp(p->max_gear, 1, 5), gw = BOT_GW_PROFILE; /* W732 Kennzahl: Grund unter dem 5. Gang */
    /* W732: Schalten und Bremsen nach dem Tempo ueber 0,2 s (Spur je Tick verrauscht: Spitzen loesten Bremsen/Zurueckschalten aus); das Gleichgewicht
     * (W702) bleibt beim Tempo je Tick */
    double spd = c->own->vavg_ok ? c->own->vavg : c->speed;
    c->s->dbg_face = c->want_face; c->s->dbg_head = c->want_heading; c->s->dbg_speed = v; c->s->dbg_nw = c->nav_why; /* W696 DIAG (Spur) */
    /* W685 Marschfahrt: im Spiel bringt der 4. Gang nur 60 %, der 5. 100 % der Spitze (loc_bot gear_speed) - Veteranen krochen mit
     * Gang 4 zum Gefecht (Lauf AV3/VV3: 22 % der Lebenszeit ohne Ziel, ~50 % ausser Reichweite). Wie ein guter Spieler: auf freiem
     * Gelaende fern vom Gefecht (kein Ziel oder > 2,5 x Waffenreichweite) volle Fahrt im 5. Gang; im Gefecht, nahe Bebauung (Raster/
     * Gebaeude in 40-60 m; Gelaende unbekannt -> nie) und im Feinplaner bleibt die Profilgrenze. Rekrut nicht (Stufenmerkmal). */
    /* W699: bis 1,3 x Reichweite (vorher 2,5 x): zwischen 1,3 und 2,5 x Reichweite fuhren Veteranen im 4. Gang (60 %) aufs Ziel zu - das
     * Heranfahren ist noch kein Gefecht (W699 w2: "reichweite" im Band < 3 x etwa so lang wie der ganze Kontakt) */
    /* W699: nahe Bebauung und im Feinplaner hoechstens der 4. Gang fuer alle - das Ass (Grenze 5) fuhr zwischen den Basisgebaeuden im
     * 5. Gang und rueckte im Mittel 55-61 s aus (Veteran 30-41 s, W699 w2, 12 Laeufe) */
    if (p->model >= 1) {
        const bot_map *m = c->m;
        int open = 0, known = (m->valid & (BOT_M_OCC | BOT_M_BUILDINGS)) != 0; /* Gelaende unbekannt: Profilgrenze, nie 5. Gang dazu */
        /* W696: Bebauung erst ab 25 m Naehe (vorher 40 m: Veteranen fuhren 40 s mit 13 m/s im 4. Gang an den Basisgebaeuden entlang,
         * Spur T4b - der 5. Gang bringt dort 27 m/s) */
        if (m->valid & BOT_M_OCC) open = bot_occ_max(m, c->own->pos.x, c->own->pos.z, 25.0) == 0 && !bot_building_hit(m, c->own->pos.x, c->own->pos.z, 25.0);
        else if (m->valid & BOT_M_BUILDINGS) open = !bot_building_hit(m, c->own->pos.x, c->own->pos.z, 60.0);
        if (c->fine || (known && !open)) { if (maxg > 4) gw = c->fine ? BOT_GW_FINE : BOT_GW_BUILD; maxg = iclamp(maxg, 1, 4); }
        else if (open && maxg < 5 && !c->dodge && !c->s->unstuck_phase && v >= 0.9 * vmax && (!c->has_target || c->tdist > 1.3 * bot_direct_rmax(c)))
            maxg = 5;
        else if (maxg < 5) gw = !known ? BOT_GW_BUILD : (c->dodge || c->s->unstuck_phase) ? BOT_GW_OTHER : v < 0.9 * vmax ? BOT_GW_WANT : BOT_GW_TARGET;
        if (v > 0.3) { /* W699: Verbuendeter dicht voraus (+-50 Grad zur Fahrtrichtung): unter 25 m hoechstens 3., unter 12 m 2. Gang - am
                        * Start verkeilten sich zwei Asse, die mit 18 m/s in dieselbe Ausfahrt fuhren (w3 M0: Ausruecken 120-190 s) */
            int j;
            for (j = 0; j < BOT_MAX_VT; j++) {
                double dj;
                if (j == c->s->platz || !bot_ally(c, j)) continue;
                dj = dist2d(c->own->pos, c->w->vt[j].pos);
                if (dj < 25.0 && fabs(bot_wrap(bearing(c->own->pos, c->w->vt[j].pos) - c->want_heading)) < 0.87)
                    maxg = iclamp(maxg, 1, dj < 12.0 ? 2 : 3), gw = BOT_GW_ALLY;
            }
        }
    }
    if (fabs(v) < 0.3 && c->want_face < 9.0) e = bot_wrap(c->want_face - c->own->hull_yaw);
    else e = bot_wrap(c->want_heading - c->own->hull_yaw);
    if (fabs(v) < 0.3 && c->want_face >= 9.0) e = 0.0;
    /* Drehhebel: Fehler in ~0,4 s abbauen */
    rate = e / 0.4;
    lever = rate / bmax(c->me->turn_rate * vm->turn_full, 1e-3) * vm->lever_max;
    lever = bclamp(lever, -vm->lever_max * p->turn_frac, vm->lever_max * p->turn_frac);
    if (fabs(lever) < vm->lever_dead + 1.0 && fabs(e) > 0.02) lever = (lever < 0 ? -1.0 : 1.0) * (vm->lever_dead + 1.0);
    if (fabs(e) <= 0.02) lever = 0.0;
    if (vm->bal_v1 > vm->bal_v0) { /* W702 Gleichgewicht: Hebel nach Tempo begrenzen; fuer groessere Kurswechsel Tempo so weit zurueck, dass der
                                    * noetige Hebel erlaubt ist (kleine Korrekturen dauern nur laenger); Lampe an: Hebel halbieren, kippt: gerade */
        int bal = (c->w->valid & BOT_W_OWN_BALANCE) ? c->own->balance : 0;
        double cap = bot_bal_lever(vm, c->speed), f = fabs(lever) / bmax(vm->lever_max, 1.0), v0 = v;
        if (bal & BOT_BAL_WARN) cap = bmin(cap, 0.5 * vm->bal_lever_hi);
        if (bal & BOT_BAL_TIP) cap = 0.0;
        /* W814 Bogen auf der Anfahrt (BOT_F_MARCHARC, LOC_BOT_AI §45): fuer jeden Kursfehler ueber 0,3 rad mit vollem Hebel bremste der Fahrer auf bal_v0
         * (12 m/s) - auf der Anfahrt danach bis 30 s zurueck in den 5. Gang (W732/W734). Passt der Bogen mit dem bei diesem Tempo erlaubten Hebel
         * (Radius R = Tempo / (Drehrate x Hebelgrenze)) vor die naechste Wand (R sin e + 24 m <= freie Strecke voraus, Blick bot_arc_look) und erreicht
         * er den Lenkpunkt (2 R sin e <= Abstand), faehrt der VT ihn mit Tempo, der Hebel bleibt auf der Gleichgewichtsgrenze (kein Kippen). Nur bis
         * 0,6 rad (darueber nimmt der Fahrer ohnehin Tempo heraus), ohne Warnlampe; sonst wie bisher (W702). */
        int arc = 0;
        if (v > vm->bal_v0 && fabs(e) > 0.3 && fabs(e) <= 0.6 && f > vm->bal_lever_hi && !bal && c->nav_active == 1 && c->nav_d > 0.0 &&
            bot_arc_look(c) > 150.0) {
            double om = bmax(c->me->turn_rate * vm->turn_full * bclamp(p->turn_frac, 0.1, 1.0), 0.03) * bmax(cap, 0.05);
            double r = bmax(c->speed, 1.0) / om, se = bot_sin(fabs(e));
            c->s->ctr.ap_arc_n++;
            if (2.0 * r * se <= c->nav_d &&
                r * se + 24.0 <= bot_fine_free(c->m, c->s->lay, c->own->pos.x, c->own->pos.z, c->own->hull_yaw, bot_arc_look(c), c->me->half_w + 1.0)) {
                arc = 1;
                c->s->ctr.ap_arc_keep++;
            }
        }
        if (v > vm->bal_v0 && fabs(e) > 0.3 && f > vm->bal_lever_hi && !arc)
            v = bmin(v, vm->bal_v0 + (1.0 - bmin(f, 1.0)) / bmax(1.0 - vm->bal_lever_hi, 1e-3) * (vm->bal_v1 - vm->bal_v0));
        if (bal & (BOT_BAL_WARN | BOT_BAL_TIP)) v = bmin(v, bmax(c->speed - 3.0, vm->bal_v0)); /* nicht weiter beschleunigen */
        if (v < v0 - 1e-6 && maxg == 5) gw = BOT_GW_BAL;
        if (fabs(lever) > cap * vm->lever_max) lever = (lever < 0 ? -1.0 : 1.0) * cap * vm->lever_max;
        if (fabs(lever) < vm->lever_dead + 1.0 && cap * vm->lever_max < vm->lever_dead + 1.0) lever = 0.0;
        if (bal) c->s->ctr.bal_ticks++;
    }
    /* vor dem Anfahren erst drehen. W806 geprueft und verworfen: Kurswechsel bis 90 Grad im Bogen mit Tempo, wo der Bogen frei ist - im Gefecht
     * halbierte das den Anteil Stand/1.-2. Gang nicht ohne Preis: A/B Ass gegen Ass (Bogen nur im Gefecht) Mission 0 1:5, Treffer/min 1,93 gegen
     * 2,38, erhaltene 2,56 gegen 1,83; ueberall (auch Marsch) 6:6 mit Mission 2 1:5 (LOC_BOT_AI §37.2) */
    if (v > 0.0 && fabs(e) > 1.2) v *= 0.25, gw = maxg == 5 ? BOT_GW_TURN : gw;
    else if (v > 0.0 && fabs(e) > 0.6) v *= 0.6, gw = maxg == 5 ? BOT_GW_TURN : gw;
    if (v > 0.3) {
        for (g = 1; g <= maxg; g++) { gear = g; if (vm->gear_speed[g + 1] * vmax >= v) break; }
        if (gear < 5 && maxg == 5 && gw != BOT_GW_TURN && gw != BOT_GW_BAL) gw = BOT_GW_WANT;
        /* W662: 5. Gang erst ab 55 % seiner Spitze (darunter der 4.; Hysterese 45 %) - aus dem Stand im 5. kroch das
         * Ass-Profil im Spiel mit ~9 m/s (Lauf S22), aus dem Stand im 4. faehrt der VT ~25 m/s. Stufenweises Hochschalten
         * nach Tempo (S23-S25) war schlechter: Gangwechsel an der Schwelle bremsen den VT im Spiel. */
        /* W732: Schwellen als Fahrmodell (LoC 0,40/0,32 - der 5. Gang zieht ab ~0,32 x v_max zuegig, Gangprobe W732) */
        if (vm->gear_stage) { /* W734: Schaltfolge nach Tempo */
            int gt = stage_gear(c, spd, gear);
            if (gt < gear) gear = gt, gw = BOT_GW_ACCEL;
        } else if (gear == 5 && spd < vm->gear_speed[6] * vmax * (c->s->last_gear == 5 ? vm->g5_down : vm->g5_up)) gear = 4, gw = BOT_GW_ACCEL;
        { /* W663 Gelaende wie ein guter Spieler: im Wasser (oder kurz davor) hoechstens water_gear_max - im Spiel kommt der
           * VT im 4./5. Gang im Wasser gar nicht voran (Gangprobe G2: 0,0 m/s, 1.-3. fast wie an Land); steil bergauf
           * (ab steep_slope) hoechstens steep_gear_max (G2: 0,35-0,5 im 2. Gang 11,7 m/s, darueber kein Messwert). */
            const bot_map *m = c->m;
            double look = bmax(25.0, c->speed * 2.0), hx = bot_sin(c->want_heading), hz = bot_cos(c->want_heading);
            double ax = c->own->pos.x + hx * look, az = c->own->pos.z + hz * look, cap = 5;
            if (m->valid & BOT_M_WATER) {
                double dh = m->water_level - c->own->pos.y, da = m->water_level - bot_ground(m, ax, az);
                if (dh > 0.5 || da > 0.5 || ((c->w->valid & BOT_W_OWN_WATER) && c->own->in_water)) cap = vm->water_gear_max;
                if (dh >= vm->deep_depth || da >= vm->deep_depth) cap = bmin(cap, vm->deep_gear_max);
            }
            if (m->valid & BOT_M_HEIGHT) {
                /* wirksame Steigung: in Fahrtrichtung, schraeg am Hang mindestens 0,8 x lokales Gefaelle (Lauf I4M4: schraeg an
                 * 0,36 im 4. Gang stehengeblieben); am Hang aus dem Stand im niedrigen Gang anfahren */
                double px = c->own->pos.x, pz = c->own->pos.z, g0 = bot_ground(m, px, pz);
                double gx = (bot_ground(m, px + 25.0, pz) - bot_ground(m, px - 25.0, pz)) / 50.0;
                double gz = (bot_ground(m, px, pz + 25.0) - bot_ground(m, px, pz - 25.0)) / 50.0;
                double sd = (bot_ground(m, ax, az) - g0) / look, sl = bmax(sd, 0.8 * sqrt(gx * gx + gz * gz));
                if (sl >= vm->steep_slope || (sl >= 0.6 * vm->steep_slope && c->speed < 5.0)) cap = bmin(cap, vm->steep_gear_max);
            }
            if (cap >= 1 && gear > (int)cap) gear = (int)cap, gw = BOT_GW_TERRAIN;
        }
        c->s->last_gear = gear;
        gs = vm->gear_speed[gear + 1] * vmax;
        thr = (int)(vm->pedal_max * bclamp(v / bmax(gs, 0.1), 0.0, 1.0) + 0.5);
        if (thr > 0 && thr <= vm->pedal_dead) thr = vm->pedal_dead + 1;
        /* W732: Vollgas gewuenscht (Fahrwunsch >= v_max) heisst Vollgas - v_max ist eine Schaetzung (Nennwert x 1,85); die Gangprobe W732 mass im
         * 5. Gang 1,15-1,44 x v_max (VT 18: 53,6 statt 41,1 m/s). Mit richtig gemessenem Tempo bremste der Bot sonst ueber v_max + 3 ab. Nur auf dem
         * Marsch (kein Ziel oder weiter als 1,3 x Reichweite, wie der 5. Gang, kein Seitenschritt) - im Gefecht bleibt die bisherige Regel */
        if (v >= 0.98 * vmax && !c->dodge && (!c->has_target || c->tdist > 1.3 * bot_direct_rmax(c))) thr = vm->pedal_max;
        else if (spd > v + 3.0) { brake = vm->pedal_max / 2; thr = 0; }
    } else if (v < -0.3) {
        gear = -1;
        gs = -vm->gear_speed[0] * vmax;
        thr = (int)(vm->pedal_max * bclamp(-v / bmax(gs, 0.1), 0.0, 1.0) + 0.5);
        if (thr > 0 && thr <= vm->pedal_dead) thr = vm->pedal_dead + 1;
    } else {
        gear = 1;
        if (c->speed > 0.8) brake = vm->pedal_max;
    }
    if (c->dodge) { /* Seitenschritt: linkes Pedal halten, Richtung ueber den Drehhebel */
        lever = c->dodge * vm->lever_max;
        bot_cmd_set_pedals(out, vm->pedal_max, 0, thr);
    } else {
        bot_cmd_set_pedals(out, 0, brake, thr);
    }
    bot_cmd_set_gear(out, gear);
    c->gear_out = v > 0.3 ? gear : v < -0.3 ? -1 : 0; /* W732 Kennzahl */
    c->gear_why = v > 0.3 && gear < 5 ? gw : -1;
    if (vm->turn_sign < 0.0) lever = -lever; /* W662: Spielkonvention (LoC: positiver Hebel dreht zu -Gier) */
    bot_cmd_set_turn(out, (int)(lever < 0 ? lever - 0.5 : lever + 0.5));
}

void bot_pilot_aim(bot_ctx *c, bot_cmd *out)
{
    const bot_vehicle_model *vm = &c->m->vm;
    bot_state *s = c->s;
    int locked = (c->w->valid & BOT_W_OWN_LOCK) && c->has_target && c->own->lock_target == s->target;
    if (s->lock_cool > 0) s->lock_cool--;
    /* W685 FSS wie ein Spieler: im Gefecht (Ziel bekannt) an, nach 10 s ohne Ziel aus; nur mit FSS-Cockpit. Zustand kommt aus
     * dem Spiel (VT+0x94 Bit 16) - gedrueckt wird nur bei Abweichung, danach 20 Ticks Sperre (Umschalter, Wirkung im naechsten
     * Tick; ohne Wirkung - z. B. VT noch nicht bereit - kein Dauerdruecken). Steilfeuer in Stellung ohne FSS nur noch ohne Spielmodell (eigene
     * Elevation); W800: legt das Spiel das Rohr (vm.aim_rmax, Steilfeuer nur unter Lock, W730), fuehrt FSS die Gier jedes Schusses auf den
     * Abfangpunkt (FUN_000CCFB0) - auch in der Stellung an */
    if (s->fss_cool > 0) s->fss_cool--;
    s->fss_idle = c->has_target ? 0 : s->fss_idle + 1;
    if ((c->w->valid & BOT_W_OWN_FSS) && c->own->fss) s->ctr.fss_ticks++;
    if ((c->w->valid & BOT_W_OWN_FSS) && c->own->fss_avail && s->fss_cool == 0 && !bot_cmd_button(&s->last_cmd, BOT_BTN_FSS)) {
        int want = (s->prof.feat & BOT_F_FSS) && s->fss_idle < 200 && (s->intent != BOT_INT_ARTY || vm->aim_rmax);
        if (want != (c->own->fss != 0)) {
            bot_cmd_set_button(out, BOT_BTN_FSS, 1);
            s->fss_cool = 20;
            s->ctr.fss_press++;
        }
    }
    /* W663: Knopf nur, wenn das Spiel unser Ziel als Kandidat im Fadenkreuz hat (sonst schaltet der Knopf einen Lock ab
     * oder bleibt wirkungslos, LOC_BOT §7) */
    if (c->want_lock && (s->prof.feat & BOT_F_LOCKFIRE) && (c->w->valid & BOT_W_OWN_LOCKCAND) && c->own->lock_cand != s->target)
        c->want_lock = 0;
    /* W668: ohne Kandidaten aus dem Spiel (VT+0x384 haengt an der lokalen Sicht, Zwei-Client-Lauf T7: Desync) - deterministisch
     * schaetzen: Ziel im Kegel des Zielarms (0,08 rad + halbe Zielbreite) */
    /* W717: Gier und Nick - das Spiel prueft den Strahl in 3D (FUN_000B4C90); der Nick-Fehler zaehlt, sobald der Arm-Nick lesbar ist */
    if (c->want_lock && (s->prof.feat & BOT_F_LOCKFIRE) && !(c->w->valid & BOT_W_OWN_LOCKCAND) && (c->w->valid & BOT_W_OWN_AIM) &&
        c->has_target) {
        double ey = bot_wrap(c->tbear - c->own->aim_yaw), ep = c->t_elev - c->own->aim_pitch, cone = bot_lock_cone(c->tcaps, c->tdist);
        if (ey * ey + ep * ep > cone * cone) c->want_lock = 0;
    }
    if (c->want_lock && c->has_target && !locked && s->lock_cool == 0 && (c->w->valid & BOT_W_OWN_LOCK)) {
        if (press(c, out, BOT_BTN_LOCK)) { s->lock_cool = 8; s->ctr.locks++; }
    }
    /* W717: vor dem Fernrohr den eigenen Lock loesen (Knopf = Umschalter: ohne anderen Kandidaten loest der Druck) */
    if (c->want_scope && (c->w->valid & BOT_W_OWN_LOCK) && c->own->lock_target >= 0 && s->lock_cool == 0) {
        if (press(c, out, BOT_BTN_LOCK)) s->lock_cool = 8;
    }
    {
        /* W699: Rumpfdrehung des letzten Ticks (der Arm steht relativ zum Rumpf - dreht der Rumpf weiter, wandert das Soll mit) */
        double dh = s->hull_prev_tick == (int)c->tick - 1 ? bot_wrap(c->own->hull_yaw - s->hull_prev) : 0.0;
        double dh_max = 1.5 * c->me->turn_rate / 20.0;
        s->hull_prev = c->own->hull_yaw;
        s->hull_prev_tick = (int)c->tick;
        if (c->aim_valid && !locked) {
            int hx, hy;
            if ((s->prof.feat & BOT_F_AIMLOOP) && s->prof.arm_track > 0.0 && (c->w->valid & BOT_W_OWN_AIM)) {
                /* W699 Vorsteuerung: das Spiel naehert den Arm quadratisch an (Schritt d * |d| * 0,2387 - Ablage 0,1 rad baut sich
                 * erst in ~19 s auf 0,01 ab, ein drehender Rumpf zieht den Arm ~0,3 rad hinterher; W696 L20: groesster Haltegrund
                 * im Gefecht "Arm nicht auf dem Haltepunkt"). Der Bot sieht seinen Arm und waehlt den Hebel, der ihn im naechsten
                 * Tick um arm_track der Ablage zum Soll bringt (Rumpfdrehung vorhergesagt). Ersetzt den W663-Integrator. */
                double hull_next = bot_wrap(c->own->hull_yaw + bclamp(dh, -dh_max, dh_max));
                double ax = bot_wrap(c->own->aim_yaw - c->own->hull_yaw), rng = c->me->arm_range > 0.1 ? c->me->arm_range : 2.0;
                double want = bclamp(bot_wrap(c->aim_yaw - hull_next), -rng, rng);
                double rate = c->me->arm_rate / 20.0 * (((c->w->valid & BOT_W_OWN_FSS) && c->own->fss) ? 0.8 : 1.0);
                hx = bot_arm_lever(ax + s->prof.arm_track * (want - ax), ax, vm->aim_x_per_unit, vm->aim_gain_x,
                                   rate > 1e-4 ? rate : 0.0349, vm->lever_max);
                hy = bot_arm_lever(c->aim_pitch, c->own->aim_pitch, vm->aim_y_per_unit, vm->aim_gain_y, vm->arm_pitch_rate,
                                   vm->lever_max);
                s->ctr.arm_n++;
                if (fabs(bot_wrap(c->aim_yaw - c->own->aim_yaw)) < 0.03) s->ctr.arm_on++;
            } else {
                double rel = bot_wrap(c->aim_yaw - c->own->hull_yaw), x = rel / vm->aim_x_per_unit, y = c->aim_pitch / vm->aim_y_per_unit;
                hx = (int)(x < 0 ? x - 0.5 : x + 0.5);
                hy = (int)(y < 0 ? y - 0.5 : y + 0.5);
            }
            bot_cmd_set_aim(out, hx, hy);
        } else if (locked) { /* Spiel fuehrt die Gier; Elevation (Steilfeuer) bleibt beim Bot */
            double y = c->aim_valid ? c->aim_pitch / vm->aim_y_per_unit : 0.0;
            bot_cmd_set_aim(out, 0, (int)(y < 0 ? y - 0.5 : y + 0.5));
        } else {
            bot_cmd_set_aim(out, 0, 0);
        }
    }
}

/* W699: ein Tick des Waffenarm-Gesetzes (loc_aim_law.h, Spiel 0xAB1EF): Soll = Hebel * k, Schritt d * min(|d| * gain, 1,5) mit
 * d = Soll - Arm, hoechstens rate je Tick. Rein, Selbsttest "Armgesetz". */
double bot_arm_step(double arm, int lever, double per_unit, double gain, double rate)
{
    double d = lever * per_unit - arm, st = d * bmin(fabs(d) * gain, 1.5);
    return arm + bclamp(st, -rate, rate);
}

/* W699: Hebel (-lmax..lmax), der den Arm im naechsten Tick am naechsten an want bringt; bei gleichem Ergebnis der Hebel mit dem
 * Soll naeher an want (sanfter). Alle Hebelwerte durchprobiert (255 Auswertungen, deterministisch). */
int bot_arm_lever(double want, double arm, double per_unit, double gain, double rate, int lmax)
{
    int h, best = 0;
    double be = 1e18, bs = 1e18;
    if (fabs(per_unit) < 1e-9) return 0;
    for (h = -lmax; h <= lmax; h++) {
        double e = fabs(bot_arm_step(arm, h, per_unit, gain, rate) - want), so = fabs(h * per_unit - want);
        if (e < be - 1e-9 || (e <= be + 1e-9 && so < bs)) { be = e < be ? e : be; bs = so; best = h; }
    }
    return best;
}

/* Schritte vom aktiven zum gewuenschten Slot ueber die belegten Slots eines Blocks */
static int cycle_steps(const bot_own *own, int base, int from, int to)
{
    int k, steps = 0, cur = from;
    if (from == to) return 0;
    for (k = 0; k < 3; k++) {
        cur = base + ((cur - base + 1) % 3);
        if (own->slot[cur].weapon == BOT_NONE) continue;
        steps++;
        if (cur == to) return steps;
    }
    return 0;
}

void bot_pilot_weapons(bot_ctx *c, bot_cmd *out)
{
    bot_state *s = c->s;
    const bot_own *own = c->own;
    if (s->sel_cool > 0) s->sel_cool--;
    if (c->w->valid & BOT_W_OWN_WEAPONS) {
        if (s->sel_main_press > 0) {
            if (press(c, out, BOT_BTN_SEL_MAIN)) s->sel_main_press--;
            if (s->sel_main_press == 0) s->sel_cool = c->m->vm.weapon_switch_ticks + 12;
        } else if (s->sel_sub_press > 0) {
            if (press(c, out, BOT_BTN_SEL_SUB)) s->sel_sub_press--;
            if (s->sel_sub_press == 0) s->sel_cool = c->m->vm.weapon_switch_ticks + 12;
        } else if (s->sel_cool == 0 && !own->switching) {
            if (s->want_main >= 0 && s->want_main != own->active_main) {
                s->sel_main_press = cycle_steps(own, 0, own->active_main, s->want_main);
                if (s->sel_main_press) s->ctr.switches++;
            } else if (s->want_sub >= 3 && s->want_sub != own->active_sub) {
                s->sel_sub_press = cycle_steps(own, 3, own->active_sub, s->want_sub);
                if (s->sel_sub_press) s->ctr.switches++;
            }
        }
    }
    if (c->fire_main && !own->switching) bot_cmd_set_button(out, BOT_BTN_FIRE_MAIN, 1);
    if (c->fire_sub && !own->switching) bot_cmd_set_button(out, BOT_BTN_FIRE_SUB, 1);
    if (s->scope_press > 0) s->scope_press--;
    if ((c->w->valid & BOT_W_OWN_SCOPE) && c->want_scope != own->scope && s->scope_press == 0) {
        if (press(c, out, BOT_BTN_F1)) s->scope_press = 10;
    }
    if (c->chaff && s->chaff_cool == 0) {
        if (press(c, out, BOT_BTN_CHAFF)) { s->chaff_cool = 30; s->ctr.chaff++; }
    }
    if (s->chaff_cool > 0) s->chaff_cool--;
}

/* W691 Ausstieg (Eject, Satz-Bit 4 = Pad-Index 7, FUN_0001AC70/FUN_0001CAE0; Wirkung FUN_000B0940 -> VT+0xBC Bit 9, FUN_000B3650 -> VT+0x94
 * Bit 14). Belege (w245_decall, LOC_BOT_AI §18.5): ein Ausstieg VOR der Zerstoerung kostet dasselbe wie die Zerstoerung (Seitenpunkte -
 * VT-Preis FUN_00029B70, ein Tod), der Gegner bekommt nur keinen Abschuss, und der VT ist weg. NACH der Zerstoerung (VT+0x94 Bit 13) bleibt
 * ~100 Ticks ein Fenster (danach VT+0x98 Bit 25 = KIA): dort kostet der Ausstieg nichts und rettet den Piloten - das tut ein Mensch immer.
 * Stufen: Reaktion 4 x Profil-Reaktionszeit (Rekrut 1,8-5,4 s, verpasst das Fenster manchmal; Godlike 2 Ticks). */
void bot_eject_wreck(bot_ctx *c, bot_cmd *out)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    int delay;
    if (s->wreck_since < 0) {
        s->wreck_since = (int)c->tick;
        delay = (int)(4.0 * p->reaction_s * 20.0 * (0.5 + p->jitter * bot_rand01(s->seed, c->tick, s->platz, BR_REACT)));
        s->eject_until = (int)c->tick + (delay < 1 ? 1 : delay);
        if (delay >= 100) s->ctr.eject_kia++; /* zu spaet: das Spiel sperrt den Ausstieg (KIA) */
    }
    if (c->tick >= s->eject_until && c->tick < s->eject_until + 4) { /* 4 Ticks halten (ein Tick reicht, Rollback-sicher) */
        if (!bot_cmd_button(&s->last_cmd, BOT_BTN_EJECT)) s->ctr.eject_wreck++;
        bot_cmd_set_button(out, BOT_BTN_EJECT, 1);
    }
}

/* Vor der Zerstoerung nur mit Nutzen (Veteran und hoeher, Profil eject_hp > 0):
 *  a) gekippt (bewegungsunfaehig 15-18 s, W702) unter Beschuss mit wenig LP - der VT ist verloren, so geht er ohne Abschuss fuer den Gegner und
 *     der Neustart-Countdown laeuft frueher;
 *  b) 60 s festgefahren in diesem Leben ohne Ziel in Reichweite, nur ohne Punkteabzug (CTC, Battle Royal: FUN_00029B70 zieht dort nichts ab):
 *     der VT bringt bis Missionsende nichts mehr, der Neustart kostet nichts. Im Conquest sind die Punkte das Ergebnis - Fahrtest t3 Mission 11
 *     (Tueren zu, kein Kontakt): ein fest stehender Bot stieg aus, der VT-Preis entschied die Partie. Dort also nie. */
void bot_eject_alive(bot_ctx *c, bot_cmd *out)
{
    bot_state *s = c->s;
    const bot_world *w = c->w;
    double hpf;
    int fire, why = 0;
    if (s->prof.eject_hp <= 0.0 || !(w->valid & BOT_W_OWN_HP) || w->own.hp_max <= 0.0 || w->own.hp <= 0.0) return;
    if (c->tick < s->eject_until + 4 && s->eject_until > 0 && s->wreck_since < 0 && bot_cmd_button(&s->last_cmd, BOT_BTN_EJECT)) {
        bot_cmd_set_button(out, BOT_BTN_EJECT, 1); /* laufender Ausstieg */
        return;
    }
    hpf = w->own.hp / w->own.hp_max;
    fire = ((w->valid & BOT_W_OWN_LOCKED_BY) && w->own.locked_by) || s->hp_hist[3] - s->hp_hist[0] > 0.02 * w->own.hp_max;
    if ((w->valid & BOT_W_OWN_BALANCE) && w->own.balance == BOT_BAL_TIP && fire && hpf <= s->prof.eject_hp) why = 1;
    else if (s->stuck_life >= 1200 && !(c->has_target && c->t_seen && c->tdist < 800.0) && (w->valid & BOT_W_MODE) &&
             w->mode != BOT_MODE_CONQUEST)
        why = 2;
    if (!why) return;
    if (why == 1) s->ctr.eject_tip++; else s->ctr.eject_stuck++;
    s->ctr.ejects++;
    s->eject_until = (int)c->tick;
    bot_cmd_set_button(out, BOT_BTN_EJECT, 1);
}
