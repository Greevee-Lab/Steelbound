/* bot_fire.c - W661 BOT-AI: Feuerdisziplin und Waffenwahl (Konzept §3.1, LOC_BOTS_VERHALTEN.md §2.3).
 *  - Trefferchance vor jedem Abzug (bot_p_hit): Distanz gegen Reichweite (ueber 70 % stark abgewertet), Flugzeit x
 *    Quergeschwindigkeit, Sichtlinie, Verbuendete in der Feuerlinie, Abweichung Fadenkreuz-Ziel. Feuer nur ueber
 *    der Schwelle (Profil + Knappheit + Kosten); sonst annaehern/flankieren (Taktik). Ein Lock allein ist kein Grund.
 *  - Abzug halten = Spiel regelt die Kadenz; Schnellfeuer in kurzen Salven (Profil).
 *  - Waffenwahl: erwarteter Schaden/s bei aktueller Lage x Munitionsfaktor, Wechsel nur mit Hysterese (+30 %, im
 *    Gefecht +60 %), leere Waffe -> sofort die naechstbeste. */
#include "bot_internal.h"

/* W691: Anteil der Schuesse, denen ein VT per Seitenschritt ausweichen kann (Annahme halb; volle, wenn ich diesen Gegner in der letzten Minute
 * seitlich ausweichen sah - beobachtbar, kein Wissen ueber seinen Zustand). Ein Seitenschritt lohnt nur gegen schwere Einzelgeschosse
 * (ab BOT_DODGE_MIN_DMG, Kanone/Rakete - so handeln auch die eigenen Bots, W690), und er gelingt, wenn die Flugzeit Reaktion +
 * Vorbereitung (~0,6 s) uebersteigt: W702 Turnier w4 "Dodge wirksam" 123 von 139 noetigen. MG-Kugeln (40-60) weicht niemand aus.
 * Bis 60 % ab ~1,8 s Flugzeit (Kanone 180 m/s auf 300 m: 1,67 s). Gelenkte und Steilfeuer: eigene Regeln (Chaff, Flaeche). */
static double evadable(const bot_ctx *c, const bot_weapon_caps *wc, double d)
{
    double t;
    int e = c->s->target;
    if (wc->guided || wc->indirect || wc->area || wc->dmg_per_round < BOT_DODGE_MIN_DMG || wc->v_proj <= 1.0) return 0.0;
    t = d / wc->v_proj;
    return bclamp((t - 0.6) / 1.2, 0.0, 0.6) * (e >= 0 && e < BOT_MAX_VT && c->tick - c->s->dodge_seen[e] < 1200 ? 1.0 : 0.5);
}

/* W717: Kontakt ohne Lock auf das aktuelle Ziel dauert schon laenger als BOT_LOCK_WAIT (Lock bevorzugt, aber nie Dauer-Veto) */
int bot_lock_wait_over(const bot_ctx *c)
{
    const bot_state *s = c->s;
    return s->nolock_since >= 0 && s->nolock_tgt == s->target && c->tick - s->nolock_since >= BOT_LOCK_WAIT;
}

/* W717: kann die Waffe in dieser Lage ueberhaupt schiessen? Dieselben Bedingungen wie die Feuerregel (want_fire/bot_fire_decide),
 * damit die Waffenwahl keine Waffe haelt, die das Feuer dauerhaft sperrt (Nutzer-Log 4.12.: Godlike-Bots mit Lenkrakete ohne Lock bzw.
 * Scharfschuetzengewehr, auf das ein Gegner aufgeschaltet war - Kontakt ohne Schuss, Grund "lock"/"fernrohr"): gelenkt ohne
 * erreichbaren Lock, Zielfernrohr nicht moeglich (gelockt -> in Bewegung bleiben, zu nah, Rueckzug, Rekrut ohne Stellung), teurer Schuss
 * lohnt gerade nicht (bot_ammo_worth: Lenkrakete auf Ziel nahe Deckung, Overkill - Lauf W717 M_G2N: Godlike hielt den Abstand der Rakete) */
static int slot_ready(const bot_ctx *c, int k, const bot_weapon_caps *wc)
{
    const bot_state *s = c->s;
    if (!c->has_target || !c->t_seen) return 1;
    if (!bot_ammo_worth(c, k)) return 0;
    if (wc->guided && bot_lock_wait_over(c)) return 0;
    if (wc->needs_scope && (s->prof.model < 1 || c->tdist <= 0.3 * wc->r_eff || s->intent == BOT_INT_RETREAT ||
                            ((c->w->valid & BOT_W_OWN_LOCKED_BY) && c->own->locked_by)) && s->intent != BOT_INT_SNIPE)
        return 0;
    return 1;
}

/* W717: eigene Slots fuer die Schadensrechnung der Taktik (Stellungswahl, Gefechtsmodell) - Waffen, die in dieser Lage nicht schiessen
 * koennen, zaehlen nicht (sonst hielt ein Bot mit Lenkrakete ohne Lock deren Abstand und drehte dem Ziel den Ruecken zu, S52) */
int bot_slot_ready(const bot_ctx *c, int k)
{
    const bot_wslot *sl = &c->own->slot[k];
    return sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || slot_ready(c, k, &c->m->wcaps[sl->weapon]);
}

void bot_ready_slots(const bot_ctx *c, bot_wslot out[BOT_WSLOTS])
{
    int k;
    for (k = 0; k < BOT_WSLOTS; k++) {
        out[k] = c->own->slot[k];
        if (out[k].weapon != BOT_NONE && out[k].weapon < c->m->n_weapons && !slot_ready(c, k, &c->m->wcaps[out[k].weapon])) out[k].weapon = BOT_NONE;
    }
}

static double slot_value(const bot_ctx *c, int k)
{
    const bot_wslot *sl = &c->own->slot[k];
    const bot_weapon_caps *wc;
    double v, f, d;
    if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons) return -1.0;
    wc = &c->m->wcaps[sl->weapon];
    if (!wc->usable) return -1.0;
    f = bot_ammo_factor(c, k);
    if (f <= 0.0) return -1.0;
    if (!c->has_target) return wc->dps * bmin(wc->r_eff, 800.0) / 800.0 * f * (1.0 - 0.3 * wc->cost);
    d = c->tdist;
    v = wc->dps * bot_p_hit(wc, d, 6.0, c->s->prof.lead, 0.0, 0.0, c->tcaps->radius) * f;
    if (c->s->prof.model >= 1) v *= 1.0 - evadable(c, wc, d); /* W691: MG nach Lage (Kanonengranaten werden ausgewichen) */
    if (!bot_ammo_worth(c, k)) v *= 0.1;
    if (!c->t_seen && !wc->indirect) v *= 0.3;
    if (bot_ammo_worth(c, k) && !slot_ready(c, k, wc)) v *= 0.15; /* W717 (lohnt nicht: oben schon x 0,1) */
    /* Reichweite fuer die naechste Lage behalten: auf Distanz ohne Treffer zaehlt r_eff */
    if (v <= 0.0) v = 1e-3 * wc->dps * bclamp(wc->r_max / bmax(c->tdist, 1.0), 0.0, 1.0) * f;
    return v;
}

void bot_fire_select(bot_ctx *c)
{
    bot_state *s = c->s;
    int base, k;
    if (!(c->w->valid & BOT_W_OWN_WEAPONS)) return;
    if (((c->tick + s->platz) % 10) != 0 && s->want_main >= 0) {
        /* leere aktive Waffe -> sofort neu waehlen */
        if (bot_slot_rounds(&c->own->slot[c->own->active_main], c->m) > 0) return;
    }
    for (base = 0; base <= 3; base += 3) {
        int cur = base == 0 ? c->own->active_main : c->own->active_sub, best = -1;
        double bv = 0.0, cv = (cur >= base && cur < base + 3) ? slot_value(c, cur) : -1.0, need;
        for (k = base; k < base + 3; k++) {
            double v = slot_value(c, k);
            if (v > bv) { bv = v; best = k; }
        }
        if (best < 0) continue;
        /* W691 (MG nach Lage): ein Wechsel kostet ~1,5 s Feuer (weapon_switch_ticks) - im Gefecht lohnt er ab 25 % Vorteil (vorher 60 %: das
         * MG kam gegen die Kanone nie an), sonst ab 10 %; nach einem Wechsel 5 s Ruhe (kein Pendeln), ausser die aktive Waffe ist wertlos */
        need = (c->has_target && cv > 0.0 && c->t_seen && c->tdist < 1.2 * c->m->wcaps[c->own->slot[cur].weapon].r_max) ? 1.25 : 1.1;
        if (cv > 0.0 && c->tick - s->wsel_tick[base ? 1 : 0] < 100) need = 1e9;
        if (cv <= 0.0 || bv > need * cv) {
            if (best != cur) s->wsel_tick[base ? 1 : 0] = (int)c->tick;
            if (base == 0) s->want_main = best; else s->want_sub = best;
        } else {
            if (base == 0) s->want_main = cur; else s->want_sub = cur;
        }
    }
}

static int burst_len(const bot_ctx *c, const bot_weapon_caps *wc, int slot)
{
    double disc = c->s->prof.ammo_discipline, t;
    if (wc->cycle_s < 1.0 && wc->cls == BOT_WC_MG) {
        /* W702 (Nutzer 3.12.: "Lock-on, FSS an und ballern"): unter 400 m mit Ueberschuss Dauerfeuer - im Kontakt lagen 79-90 % der Zeit
         * unter 400 m, die 1000+ MG-Schuss bestimmen den Munitionsrest (Lauf R5) */
        if (c->has_target && c->tdist < 400.0 && bot_ammo_surplus(c, slot) >= 0.25) return 1000000;
        /* W699: mit Ueberschuss bis 2,5-fach laengere Salven (MG-Vorraete ~1000 Schuss, W696 endete mit 97 % Rest) */
        t = (40.0 * (1.0 - disc) + 10.0) * (1.0 + 1.5 * bot_ammo_surplus(c, slot));
        return (int)(t * (0.8 + 0.4 * bot_rand01(c->s->seed, c->tick, c->s->platz, BR_BURST)));
    }
    return 1000000; /* Einzelschuss/Salve: halten, Spiel regelt die Kadenz */
}

/* W685: Haltegrund zaehlen (je Waffe) und fuer die Feuerlage des Ticks merken */
static int hold(bot_ctx *c, int why)
{
    c->s->ctr.hold_why[why]++;
    c->why = why;
    return 0;
}

/* Feuerentscheidung fuer einen Slot; 1 = Abzug halten */
static int want_fire(bot_ctx *c, int k, double aim_err, double lead, double vcross, int locked)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    const bot_wslot *sl = &c->own->slot[k];
    const bot_weapon_caps *wc;
    double ph, thr, en = (c->w->valid & BOT_W_OWN_ENERGY) && c->own->energy_max > 0.0 ? c->own->energy / c->own->energy_max : 1.0;
    if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || sl->mag <= 0) { c->why = BOT_FS_NOWPN; return 0; }
    wc = &c->m->wcaps[sl->weapon];
    if (!wc->usable) { c->why = BOT_FS_NOWPN; return 0; }
    /* W685: ausserhalb der Reichweite zuerst (bot_p_hit waere ohnehin 0) - sonst zaehlte ein ferner, verdeckter Gegner als "sicht" */
    if (c->tdist > wc->r_max || c->tdist < wc->r_min) return hold(c, BOT_HOLD_RANGE);
    if (!c->t_seen && !wc->indirect) return hold(c, BOT_HOLD_UNSEEN);
    /* W719: Steilfeuer nur als Zielwaffe - sonst steht der Arm auf dem Direktfeuer-Nick der Hauptwaffe und die Granate fliegt flach irgendwohin
     * (Turnier W719: Haubitze ausserhalb der Absicht Artillerie, Trefferquote hing an der Rohrhoehe der Hauptwaffe, 14 bzw. 8 %) */
    if (wc->indirect && k != c->aim_slot) return hold(c, BOT_HOLD_AIM);
    if (!wc->indirect && bot_friend_in_line(c, c->tpos)) { s->ctr.holds_fire++; return hold(c, BOT_HOLD_FRIEND); }
    if (wc->needs_scope && (c->w->valid & BOT_W_OWN_SCOPE) && !c->own->scope) return hold(c, BOT_HOLD_SCOPE);
    if (wc->needs_still && c->speed > 1.0) return hold(c, BOT_HOLD_MOVING);
    if (wc->energy_req > 0.0 && en < wc->energy_req - 1e-6) return hold(c, BOT_HOLD_ENERGY);
    if (wc->guided && !locked && (c->w->valid & BOT_W_OWN_LOCK)) return hold(c, BOT_HOLD_NOLOCK);
    /* W663: im Spiel trifft freies Zielen kaum (Lauf I7M2: ohne Lock 1/186, mit Lock 47/143; mit Lock fuehrt das Spiel
     * die Waffe selbst auf die Zielmitte) -> Direktfeuer nur mit Lock, frei hoechstens bei sehr kleinem Zielfehler */
    /* W663: freies Feuer nur, wenn der Arm wirklich auf dem Haltepunkt steht: Ablage auf Zieldistanz unter dem
     * Trefferradius (Lauf D4M0: Bots schossen, waehrend der Arm noch schwenkte - Soll 1,16 / Ist 0,43 rad - oder das Ziel
     * ausserhalb der Armreichweite lag). Rekrut doppelt so grosszuegig. */
    /* W685: Bezug ist der eigene Haltepunkt (mit der Profil-Streuung, die der Bot - wie ein Mensch - nicht kennt), Grenze die
     * halbe Zielbreite (+ Splitterradius, halbe Waffenstreuung) auf Zieldistanz: der Arm hat sich auf den Haltepunkt
     * eingependelt. Vorher Bezug = wahrer Haltepunkt mit 0,7 x Zielbreite: die Veteranen-Streuung (0,022 rad) lag auf 300 m
     * schon ueber der Grenze -> Feuer halten statt (manchmal) daneben schiessen (Lauf VV0: "arm" 16 % der Lebenszeit). */
    /* W699 Toleranzkegel: Freigabe, sobald der Arm im Kegel der ganzen Zielbreite (+ Splitter, halbe Streuung, 1 m) steht - mit
     * Munitionsueberschuss bis 1,8-fach (Druckfeuer: lieber oefter schiessen und auch mal nicht treffen, Nutzer 2.12.). Seit der
     * Hebel-Vorsteuerung (bot_pilot_aim) steht der Arm in wenigen Ticks im Kegel; vorher kroch er heran (W696 L20 "arm"). */
    if ((p->feat & BOT_F_AIMGATE) && !locked && !wc->indirect && !wc->melee && (c->w->valid & BOT_W_OWN_AIM)) {
        double d = bmax(c->tdist, 10.0), e = fabs(bot_wrap(c->own->aim_yaw - c->aim_yaw));
        double lim = (bmin(c->tcaps->radius, 6.0) + (wc->area ? 0.7 * wc->area_radius : 0.0) + 0.5 * d * wc->spread + 1.0) / d;
        if (p->model == 0) lim *= 2.0;
        lim *= 1.0 + 0.8 * bot_ammo_surplus(c, k);
        if (e > bmax(lim, 0.012)) {
            double rel = bot_wrap(c->aim_yaw - c->own->hull_yaw), rng = c->me->arm_range > 0.1 ? c->me->arm_range : 2.0;
            double dh = s->hull_prev_tick == (int)c->tick - 1 ? fabs(bot_wrap(c->own->hull_yaw - s->hull_prev)) : 0.0;
            s->ctr.arm_why[fabs(rel) > rng ? 0 : (dh > 0.01 ? 1 : (c->tick - s->target_since < 20 ? 2 : 3))]++;
            return hold(c, BOT_HOLD_AIM);
        }
    }
    if (c->m->vm.lock_fire && (p->feat & BOT_F_LOCKFIRE) && !locked && (c->w->valid & BOT_W_OWN_LOCK) && !wc->indirect &&
        !wc->needs_scope && !wc->melee && !(aim_err < 0.03 && c->tdist < 120.0) &&
        !((p->feat & BOT_F_LEADFREE) && (p->feat & BOT_F_AIMGATE) && c->m->vm.lock_lead < 0.2 && c->lead_m > 4.0) && /* Vorhalt: frei, Freigabe prueft den Arm */
        /* W668 Sperrfeuer: Munitionsueberschuss (Lauf C3M2: Bots endeten mit vollem Bestand, Nutzer 1.12.: "schiessen kaum")
         * mit billiger Munition auch ohne Lock, wenn das Ziel sichtbar und nah ist und der Arm auf dem Haltepunkt steht.
         * W696: bis 0,85 x Reichweite (Ueberschuss jetzt auch je Leben: Druckfeuer aus der Bewegung, Lauf E1av lock=414 Ticks) */
        /* W699: freies Druckfeuer fuer alle ungelenkten Waffen bis auf die teuersten (Kanonen lagen mit Kosten 0,4-0,55 ueber der alten
         * Grenze 0,35 und warteten auf den Lock, W696 L20 "lock" 5-15 Tsd. Ticks) bis zur vollen Reichweite, sobald ein Viertel
         * Ueberschuss da ist; der Arm traegt seit der Vorsteuerung (W663 I7M2 "ohne Lock 1/186" war der kriechende Arm) */
        /* W717: Lock bevorzugt, kein Dauer-Veto - kommt er nach BOT_LOCK_WAIT nicht (Spiel-Kandidat verlangt den Strahl im engen Kegel,
         * Sichtlinie nach Spielkollision), schiessen alle ungelenkten Waffen frei, sobald der Arm auf dem Haltepunkt steht; die
         * Trefferschwelle (Knappheit, Kosten) entscheidet weiter. Vorher warteten Kosten > 0,7 (HVM-la 0,97, Mk21-R/Mk34-R 0,83) und
         * knappe Bestaende unbegrenzt auf den Lock (Nutzer: "lieber oefter schiessen und auch mal nicht treffen") */
        !(c->t_seen && !wc->guided && c->tdist <= wc->r_max && ((p->feat & BOT_F_AIMGATE) || aim_err < 0.05) &&
          ((wc->cost <= 0.7 && bot_ammo_surplus(c, k) >= 0.25) || bot_lock_wait_over(c)))) {
        return hold(c, BOT_HOLD_NOLOCK);
    }
    /* Ausweich-Reserve: Gauss/Railgun nur, wenn gerade nicht gelockt (Ass/Veteran) */
    if (wc->energy_req >= 0.85 && !wc->melee && p->energy_discipline > 0.2 && (c->w->valid & BOT_W_OWN_LOCKED_BY) && c->own->locked_by) return hold(c, BOT_HOLD_ENERGY);
    if (!bot_ammo_worth(c, k)) { s->ctr.holds_fire++; return hold(c, BOT_HOLD_WORTH); }
    ph = bot_p_hit(wc, c->tdist, vcross, lead, aim_err, c->speed, c->tcaps->radius);
    /* Schwelle: Profil + Knappheit; teure Schuesse kosten erst, wenn die Munition knapp wird (Budget §5) */
    {
        double sc = bot_ammo_scarcity(c, k);
        /* W668: Ueberschuss senkt die Grundschwelle (W696: bis auf 40 %); unter Lock fuehrt das Spiel die Waffe (Lauf I7M2: mit
         * Lock 47/143 Treffer) -> Schwelle x 0,7 */
        thr = p->fire_threshold * (1.0 - 0.6 * bot_ammo_surplus(c, k)) * (locked && !wc->guided ? 0.7 : 1.0) +
              (0.4 + 0.3 * wc->cost) * sc * p->ammo_discipline;
    }
    if (wc->indirect) /* Steilfeuer: Flaechenwirkung ueber viele Schuesse, Schwelle nur aus Knappheit */
        thr = 0.6 * p->fire_threshold + 0.25 * bot_ammo_scarcity(c, k) * p->ammo_discipline;
    if (wc->needs_scope) { /* Zielfernrohr-Waffe: nur kleine Quergeschwindigkeit (radial/stehend) */
        thr += 0.1 * p->ammo_discipline;
        if (p->model >= 1 && vcross > 6.0) { s->ctr.holds_fire++; return hold(c, BOT_HOLD_PHIT); }
    }
    thr = bmin(thr, 0.92);
    if (ph < thr) { if (ph > 0.0) s->ctr.holds_fire++; return hold(c, c->tdist > wc->r_max || c->tdist < wc->r_min ? BOT_HOLD_RANGE : BOT_HOLD_PHIT); }
    return 1;
}

void bot_fire_decide(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    const bot_vehicle_model *vm = &c->m->vm;
    const bot_weapon_caps *wm = 0;
    double lead, t, aim_err, vcross, lx, lz, nx, nz, dy;
    int locked, k, wslot = 0;
    c->fire_main = c->fire_sub = 0;
    c->want_scope = 0;
    if (!c->has_target) { c->aim_valid = 0; s->ctr.fstate[BOT_FS_NOTGT]++; return; }
    /* W690: Kontakt-Zeit (Ziel sichtbar und in Reichweite einer Waffe mit Munition; Steilfeuer auch ohne Sicht) */
    for (k = 0; k < BOT_WSLOTS; k++) {
        const bot_wslot *sl = &c->own->slot[k];
        const bot_weapon_caps *wk;
        if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || bot_slot_rounds(sl, c->m) <= 0) continue;
        wk = &c->m->wcaps[sl->weapon];
        if (wk->usable && (c->t_seen || wk->indirect) && c->tdist <= wk->r_max && c->tdist >= wk->r_min) {
            s->ctr.contact++;
            if (s->first_contact < 0) { /* W696: erster Kontakt dieses Lebens */
                s->first_contact = (int)c->tick;
                s->ctr.first_sum += (uint32_t)(c->tick - s->run_since);
                s->ctr.first_n++;
            }
            break;
        }
    }
    /* Zielwaffe: Hauptwaffe; Steilfeuer-Nebenwaffe in Artillerie-Stellung oder ohne Hauptwaffe */
    if (c->own->active_main >= 0 && c->own->active_main < 3 && c->own->slot[c->own->active_main].weapon < c->m->n_weapons) {
        wm = &c->m->wcaps[c->own->slot[c->own->active_main].weapon];
        wslot = c->own->active_main;
    }
    if (c->own->active_sub >= 3 && c->own->active_sub < BOT_WSLOTS && c->own->slot[c->own->active_sub].weapon < c->m->n_weapons) {
        const bot_weapon_caps *ws = &c->m->wcaps[c->own->slot[c->own->active_sub].weapon];
        /* W719: Steilfeuer wird Zielwaffe auch dann, wenn die Hauptwaffe das Ziel nicht erreicht (Anfahrt, Ziel hinter dem Huegel) */
        if (!wm || (ws->indirect && (s->intent == BOT_INT_ARTY ||
                                     ((c->tdist > wm->r_max || c->tdist < wm->r_min) && c->tdist <= ws->r_max && c->tdist >= ws->r_min)))) {
            wm = ws;
            wslot = c->own->active_sub;
        }
    }
    c->aim_slot = wm ? wslot : -1;
    locked = (c->w->valid & BOT_W_OWN_LOCK) && c->own->lock_target == s->target;
    /* W717: Kontakt ohne Lock (Ziel sichtbar in Reichweite der Zielwaffe) - Beginn merken, bei Lock/Zielwechsel/Kontaktende neu */
    if (locked || !c->t_seen || !wm || c->tdist > wm->r_max || c->tdist < wm->r_min || !(c->w->valid & BOT_W_OWN_LOCK)) {
        s->nolock_since = -1;
    } else if (s->nolock_since < 0 || s->nolock_tgt != s->target) {
        s->nolock_since = (int)c->tick;
        s->nolock_tgt = s->target;
    }
    /* Lock-On nutzen: in Reichweite, Sicht, im Kegel */
    c->want_lock = c->t_seen && c->tdist <= vm->lock_range &&
                   fabs(bot_wrap(c->tbear - c->own->aim_yaw)) <= vm->lock_cone + 0.6;
    /* W717: Fernrohr-Waffe als Zielwaffe -> kein Lock: im Spiel kommt das Fernrohr unter eigenem Lock nicht (Lauf M_A2N: Scharfschuetze
     * 2196 Kontakt-Ticks gelockt, 2095 Ticks Haltegrund "fernrohr", 12 Schuss) und das Fernrohr loest den Lock ohnehin (FUN_000B8B00,
     * VT+0x98 Bit 2); die Fernrohr-Waffe schiesst frei (LOCKFIRE nimmt sie aus). Bestehender Lock: bot_pilot_aim loest ihn. */
    if (wm && wm->needs_scope) c->want_lock = 0;
    /* Vorhalt: Ass voll (Profil), Veteran halb, Rekrut keiner; unter Lock gibt das Spiel vm->lock_lead */
    lead = p->model >= 2 ? p->lead : (p->model == 1 ? 0.5 * p->lead : 0.0);
    t = wm ? bot_t_flight(wm, c->tdist) : 0.0;
    /* W723: Steilfeuer fliegt 2-7 s - Flugzeit fuer die Entfernung zum Vorhaltepunkt (eine Iteration), s. Elevation unten */
    if (wm && wm->indirect && lead > 0.0)
        t = bot_t_flight(wm, bot_hypot2(c->tpos.x + c->tvel.x * t * lead - c->own->pos.x, c->tpos.z + c->tvel.z * t * lead - c->own->pos.z));
    lx = c->tpos.x + c->tvel.x * t * lead;
    lz = c->tpos.z + c->tvel.z * t * lead;
    c->lead_m = bot_hypot2(c->tvel.x * t * lead, c->tvel.z * t * lead);
    /* W663: braucht der Schuss einen Lock (LOCKFIRE) und es gibt noch keinen, auf die Zielmitte zielen - der Lock-Kandidat
     * des Spiels braucht das Ziel im Fadenkreuz; mit 90 % Vorhalt bekam das Ass nie einen Lock (Lauf L1M2: Ass 45 Schuss,
     * Veteran 162). Vorhalt bleibt fuer freies Feuer (LEADFREE) und unter Lock ist er ohnehin ohne Wirkung. */
    if ((p->feat & BOT_F_LOCKFIRE) && vm->lock_fire && !locked && (c->w->valid & BOT_W_OWN_LOCK) && wm && !wm->indirect &&
        !wm->needs_scope && !((p->feat & BOT_F_LEADFREE) && vm->lock_lead < 0.2 && c->lead_m > 4.0)) {
        lx = c->tpos.x;
        lz = c->tpos.z;
    }
    /* W663: Lock zielt auf die Zielmitte ohne Vorhalt - gegen querfahrende Ziele (Vorhalt > 4 m) frei zielen */
    if ((p->feat & BOT_F_LEADFREE) && vm->lock_lead < 0.2 && c->lead_m > 4.0 && wm && !wm->guided && !wm->indirect && !wm->needs_scope)
        c->want_lock = 0;
    /* Zielstreuung: langsam wandernder Fehler (alle 0,5 s neu) */
    {
        int64_t slot = c->tick / 10;
        double n = bot_rand01(s->seed, slot, s->platz, BR_AIM_X) + bot_rand01(s->seed, slot, s->platz, BR_AIM_Y) - 1.0;
        c->aim_true = bot_atan2(lx - c->own->pos.x, lz - c->own->pos.z);
        c->aim_yaw = c->aim_true + n * p->aim_spread;
    }
    /* W719 Zielgeometrie je VT-Typ (Laufzeitwerte, LOC_BOT_AI §20): der Lock-Kandidat prueft den Fadenkreuz-Strahl vom Augenknoten (16-21 m)
     * auf den Zielknoten des Gegners, freies Feuer fliegt vom Abschusspunkt der Waffe (Haupt 12-15 m, Neben je Typ) in Rohrrichtung. Vorher fest
     * Waffe 14 m / Ziel 9 m fuer alles. Lock gesucht (noch keiner, Wartezeit laeuft): Arm auf den Strahl zum Zielknoten, sonst Rohr vom
     * Abschusspunkt auf den Zielknoten. */
    {
        /* Flaechenwaffen (Steilfeuer, Mehrfachraketen) auf den Boden unter dem Ziel: die Bahn faellt flach ein (Haubitze ueber den Zielhebel hoechstens
         * 0,78 rad), ein Haltepunkt 15 m ueber dem Boden setzt den Einschlag ~50 m hinter das Ziel - der Splitterradius (22 m) verfehlt (W719-Turnier
         * mit Zielknoten: Steilfeuer 14 -> 8 % Treffer) */
        double th = c->tpos.y + c->tcaps->aim_h, dy_eye = th - (c->own->pos.y + c->me->eye_h);
        dy = (wm && wm->area ? c->tpos.y : th) - (c->own->pos.y + c->me->muzzle_h[wslot >= 3 ? 1 : 0]);
        c->t_elev = bot_atan2(dy_eye, bmax(c->tdist, 1.0));
        c->aim_pitch = (c->want_lock && !locked && !bot_lock_wait_over(c)) ? c->t_elev : bot_atan2(dy, bmax(c->tdist, 1.0));
    }
    if (wm && wm->indirect) {
        /* W723: Elevation fuer die Entfernung zum Vorhaltepunkt - vorher die aktuelle Entfernung, der Vorhalt wirkte nur in der Seite: ein
         * an- oder abfahrendes Ziel (10 m/s, 3-7 s Flugzeit) lag 30-70 m vor oder hinter dem Einschlag, Splitterradius 22 m (Ersatzwelt S54:
         * 0-1 von 12 Treffern gegen 8-11 auf ein stehendes Ziel). Die W719-Anfahrt (direkt auf Kampfdistanz statt Kreisbahn) machte genau
         * diese Bewegung haeufiger: Steilfeuer Mission 2 im Turnier Ass-Veteran 12,8 -> 4,7 % (W719c) */
        double pitch, dl = bot_hypot2(lx - c->own->pos.x, lz - c->own->pos.z);
        double maxp = fabs(vm->aim_y_per_unit) * vm->lever_max; /* W717: Vorzeichen = Hebelrichtung */
        if (!bot_ballistic_pitch(wm->v_proj, wm->gravity, dl, dy, 1, &pitch) || pitch > maxp)
            bot_ballistic_pitch(wm->v_proj, wm->gravity, dl, dy, 0, &pitch);
        c->aim_pitch = pitch;
        s->arty_pitch = pitch;
    } else if (wm && wm->gravity > 0.05 && wm->v_proj > 1.0) {
        double pitch;
        if (bot_ballistic_pitch(wm->v_proj, wm->gravity, c->tdist, dy, 0, &pitch)) c->aim_pitch = pitch;
    }
    c->aim_valid = 1;
    if (c->tick < s->react_until) { s->ctr.fstate[BOT_FS_REACT]++; return; }
    /* Quergeschwindigkeit des Ziels zur Schusslinie (+ eigene Querbewegung) */
    nx = bot_sin(c->tbear);
    nz = bot_cos(c->tbear);
    vcross = fabs(c->tvel.x * nz - c->tvel.z * nx) + 0.5 * fabs(c->own->vel.x * nz - c->own->vel.z * nx);
    /* W685: unter Lock mit FSS fuehrt das Spiel auf den Abfangpunkt (FUN_000CCFB0/FUN_000D3550) - Vorhalt ~0,9 (Ausweichen bleibt) */
    if (locked) { aim_err = 0.004; lead = ((c->w->valid & BOT_W_OWN_FSS) && c->own->fss) ? 0.9 : vm->lock_lead; }
    else if (c->w->valid & BOT_W_OWN_AIM) aim_err = fabs(bot_wrap(c->aim_yaw - c->own->aim_yaw)) * 0.5 + p->aim_spread * 0.5;
    else aim_err = p->aim_spread;
    if (s->intent == BOT_INT_SNIPE) c->want_scope = c->speed < 2.0 && dist2d(c->own->pos, s->goal) < 40.0;
    /* W663: Zielfernrohr-Waffe aktiv und Ziel sichtbar in Reichweite -> Fernrohr an, auch ausserhalb der Stellung (sonst
     * schoss der Scharfschuetze im Angriff nie: Feuer-Zaehler "fernrohr" 7472 Ticks in Lauf G2M4) */
    if (wm && wm->needs_scope && c->t_seen && c->tdist <= wm->r_max && c->tdist >= wm->r_min && c->tdist > 0.3 * wm->r_eff &&
        p->model >= 1 && !c->dodge && !s->unstuck_phase && c->tick >= s->react_until && s->snipe_reloc_until <= (int)c->tick &&
        !((c->w->valid & BOT_W_OWN_LOCKED_BY) && c->own->locked_by) && s->intent != BOT_INT_RETREAT) {
        c->want_speed = 0.0; /* zum Schuss anhalten (Fernrohr-Waffe trifft nur im Stand) */
        /* W719: im Stand den Rumpf zum Ziel drehen - die Ausrichtung am Ende von bot_tactic_move sah noch das Fahrtempo und setzte keine
         * Blickrichtung; lag das Ziel ausserhalb des Armbereichs, stand der Scharfschuetze dauerhaft mit Haltegrund "fernrohr"/"arm" (Lauf
         * W717 M_G4N, VT 13: 1181/875 Ticks; Ersatzwelt S53) */
        if (fabs(bot_wrap(c->tbear - c->own->hull_yaw)) > 0.5 * c->me->arm_range) c->want_face = c->tbear;
        c->want_scope = c->speed < 2.0;
    }
    /* Feuer halten bis zum toten Winkel (Flankieren), ausser bei sicherem Abschuss */
    if (s->flank_hold_tgt != s->target) {
        s->flank_hold_tgt = s->target;
        s->flank_hold_ticks = 0;
        s->flank_best_phi = 0.0;
        s->flank_prog_tick = (int)c->tick;
    }
    if (s->flank_hold && s->flank_hold_ticks < BOT_FLANK_HOLD_MAX) { /* W685: Halten nur, solange die Flanke vorankommt */
        double phi = fabs(bot_wrap(bearing(c->tpos, c->own->pos) - c->tyaw));
        if (s->flank_hold_ticks == 0 && s->flank_best_phi <= 0.0) { s->flank_best_phi = phi; s->flank_prog_tick = (int)c->tick; }
        if (phi >= s->flank_best_phi + 0.03) { s->flank_best_phi = phi; s->flank_prog_tick = (int)c->tick; }
        if (c->tick - s->flank_prog_tick > BOT_FLANK_STALL && wm && c->tdist <= wm->r_max) s->flank_hold_ticks = BOT_FLANK_HOLD_MAX;
    }
    /* W699: Flanken-Feuerpause nur bei knapper Munition - mit Ueberschuss schiesst der Bot schon auf dem Weg in die Flanke */
    if (s->flank_hold && wm && bot_ammo_surplus(c, wslot) >= 0.5) s->flank_hold_ticks = BOT_FLANK_HOLD_MAX;
    if (s->flank_hold && !(c->t_hp_est < 0.2 * c->tcaps->hp) && s->flank_hold_ticks < BOT_FLANK_HOLD_MAX) {
        /* W662: nur in Waffenreichweite zaehlen (sonst gibt es nichts zu halten), begrenzt je Ziel - ein stehendes
         * oder langsames Ziel wird sonst nie beschossen (Lauf S11: Veteran-Leichter flankierte 2300 Ticks ohne Schuss) */
        if (wm && c->tdist <= wm->r_max) { s->flank_hold_ticks++; s->ctr.holds_fire++; s->ctr.hold_why[BOT_HOLD_FLANK]++; }
        s->ctr.fstate[wm && c->tdist <= wm->r_max ? BOT_HOLD_FLANK : BOT_HOLD_RANGE]++;
        return;
    }
    if (s->burst_pause > 0) { s->burst_pause--; s->ctr.fstate[BOT_FS_BURST]++; return; }
    {
        int why = BOT_FS_NOWPN;
        for (k = 0; k < 2; k++) {
            int slot = k == 0 ? c->own->active_main : c->own->active_sub;
            int f;
            if (slot < 0 || slot >= BOT_WSLOTS) continue;
            c->why = BOT_FS_NOWPN;
            f = want_fire(c, slot, aim_err, lead, vcross, locked);
            if (k == 0) c->fire_main = f; else c->fire_sub = f;
            if (why == BOT_FS_NOWPN) why = c->why; /* Hauptwaffe zuerst, ohne Hauptwaffe der Grund der Nebenwaffe */
        }
        s->ctr.fstate[(c->fire_main || c->fire_sub) ? BOT_FS_FIRE : why]++;
        if ((c->fire_main || c->fire_sub) && s->target >= 0) { /* W691 Teamkennzahlen (nur Zaehler) */
            s->ctr.fire_ticks++;
            if (s->target == s->team_focus) s->ctr.focus_ticks++;
            if (bot_team_crossfire(c, s->target)) s->ctr.cross_ticks++;
        }
        if (!(c->fire_main || c->fire_sub) && why == BOT_HOLD_RANGE && wm) {
            double q = c->tdist / bmax(wm->r_max, 1.0);
            s->ctr.range_int[s->intent < 12 ? s->intent : 11]++;
            s->ctr.range_band[c->tdist < wm->r_min ? 3 : (q < 1.5 ? 0 : (q < 3.0 ? 1 : 2))]++;
        }
    }
    /* Salvenlaenge fuer Schnellfeuer (Hauptwaffe) */
    if (c->fire_main && wm) {
        if (s->burst_left <= 0) s->burst_left = burst_len(c, wm, wslot);
        if (--s->burst_left <= 0) {
            s->burst_pause = (int)((4.0 + 8.0 * p->ammo_discipline) * (1.0 - 0.5 * bot_ammo_surplus(c, wslot)) + 0.5);
            s->burst_left = 0;
        }
    } else {
        s->burst_left = 0;
    }
    /* Scharfschuetze/Artillerie: nach 3 Schuessen oder bei Lock auf uns Stellung wechseln */
    if ((c->w->valid & BOT_W_OWN_LOCKED_BY) && c->own->locked_by) s->locked_ticks++;
    else s->locked_ticks = 0;
    if ((s->intent == BOT_INT_SNIPE || s->intent == BOT_INT_ARTY) && p->model >= 1 &&
        (s->snipe_shots >= 3 || (s->locked_ticks >= 20 && c->speed < 2.0))) {
        s->snipe_shots = 0;
        s->locked_ticks = 0;
        s->snipe_spot = c->own->pos; /* alte Stellung meiden */
        s->snipe_have = 0;
        s->snipe_reloc_until = (int)c->tick + 400;
        s->next_tactic = (int)c->tick;
        s->ctr.relocations++;
    }
}

/* W668: Lock-Kegel ohne Kandidaten aus dem Spiel (kleine Winkel, ohne Bibliotheks-Trigonometrie: deterministisch auf allen Clients).
 * W717: wie das Spiel (FUN_000B4C90): der Fadenkreuz-Strahl muss die Zielmitte im Radius max(R, (60 - VT+0x414) / 55 * 0,004 * d * R)
 * treffen, R = Lock-Radius des Zieltyps (7-13 m), VT+0x414 gemessen 0 -> Winkel max(R / d, 0,00436 * R) (9 m: 0,039 rad). Ohne
 * Tabellenwert die alte Schaetzung 0,08 rad + 4 m / d (Ersatzwelt ohne Typradius). */
double bot_lock_cone(const bot_vt_caps *tc, double dist)
{
    double d = bmax(dist, 10.0);
    if (tc && tc->lock_r > 0.5) return bmax(tc->lock_r / d, 0.004363636 * tc->lock_r);
    return 0.08 + 4.0 / d;
}
