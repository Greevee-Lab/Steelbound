/* bot_ammo.c - W661 BOT-AI: Munition haushalten (Konzept §3.1, LOC_BOTS_VERHALTEN.md §5).
 *  - Budget je Waffe aus Bestand und Restzeit: wer schneller verbraucht als die Zeit vergeht, wird knapp ->
 *    hoehere Feuerschwelle, kuerzere Salven (Profil: ammo_discipline; Rekrut verschiesst viel, Ass spart).
 *  - Teure Waffen (Rakete, Gauss, Sniper, Haubitze) nur auf lohnende Ziele: kein Overkill auf Ziele mit wenig LP,
 *    gelenkte Raketen nicht auf Ziele nahe Deckung.
 *  - Magazin nicht vorzeitig wechseln (Rest geht verloren): nur bei leerem Magazin oder in Ruhe fast leer. */
#include "bot_internal.h"

double bot_ammo_scarcity(const bot_ctx *c, int slot)
{
    const bot_wslot *sl = &c->own->slot[slot];
    const bot_weapon_caps *wc;
    double rounds, frac, need, sc;
    if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons) return 1.0;
    wc = &c->m->wcaps[sl->weapon];
    if (wc->ammo_total <= 0.0) return 0.0; /* ohne Munition (Nahkampf) */
    rounds = (double)bot_slot_rounds(sl, c->m);
    frac = bclamp(rounds / wc->ammo_total, 0.0, 1.0);
    /* W696: knapp erst bei wirklich wenig Munition - Reserve 25 % des Bestands, mit der Restzeit kleiner werdend (am Ende wird
     * alles verschossen). Vorher Budget gegen die Missionszeit: wer frueh schoss, wurde schon bei 70 % "knapp" - der Bestand
     * wird aber bei jedem Neustart aufgefuellt, die Bots starben mit 96-98 % Munition (Nutzer 2.12.: "Lieber oefter schiessen
     * und auch mal nicht treffen, statt mit 90 % Munition sterben"). */
    need = 0.25;
    if ((c->w->valid & BOT_W_TIME) && c->w->time_left >= 0.0 && c->s->mission_time0 > 1.0)
        need *= bclamp(c->w->time_left / c->s->mission_time0, 0.0, 1.0);
    sc = need > 0.02 ? bclamp((need - frac) / need, 0.0, 1.0) : 0.0;
    if (rounds <= 3.0) sc = bmin(1.0, sc + 0.3);
    return sc;
}

/* W668: Ueberschuss 0..1 - mehr Munition uebrig, als nach der verstrichenen Missionszeit geplant (Bestand gegen Restzeit, voll
 * bei 30 Prozentpunkten Vorsprung). Senkt die Feuerschwelle: die Bots beendeten Missionen mit 90-100 % Munition (Lauf B0M2).
 * W696: dazu je Leben - der Bestand stirbt mit dem VT (Neustart fuellt auf): ueber 45 % Bestand waechst der Ueberschuss, voll ab 80 %
 * (Lauf E1av: Verbrauch 2-4 % je Leben). Gleich fuer alle Stufen - der Unterschied liegt im Zielen, nicht im Zoegern. */
double bot_ammo_surplus(const bot_ctx *c, int slot)
{
    const bot_wslot *sl = &c->own->slot[slot];
    const bot_weapon_caps *wc;
    double frac, su;
    if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons) return 0.0;
    wc = &c->m->wcaps[sl->weapon];
    if (wc->ammo_total <= 0.0) return 0.0;
    frac = bclamp((double)bot_slot_rounds(sl, c->m) / wc->ammo_total, 0.0, 1.0);
    su = bclamp((frac - 0.45) / 0.35, 0.0, 1.0);
    if ((c->w->valid & BOT_W_TIME) && c->w->time_left >= 0.0 && c->s->mission_time0 > 1.0)
        su = bmax(su, bclamp((frac - bclamp(c->w->time_left / c->s->mission_time0, 0.0, 1.0)) / 0.3, 0.0, 1.0));
    return su;
}

double bot_ammo_factor(const bot_ctx *c, int slot)
{
    if (bot_slot_rounds(&c->own->slot[slot], c->m) <= 0) {
        const bot_wslot *sl = &c->own->slot[slot];
        if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || c->m->wcaps[sl->weapon].ammo_total > 0.0) return 0.0;
    }
    return 1.0 - 0.6 * bot_ammo_scarcity(c, slot) * c->s->prof.ammo_discipline;
}

/* lohnendes Ziel fuer eine teure Waffe? (Rekrut prueft das kaum) */
int bot_ammo_worth(const bot_ctx *c, int slot)
{
    const bot_wslot *sl = &c->own->slot[slot];
    const bot_weapon_caps *wc;
    double disc = c->s->prof.ammo_discipline;
    if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || !c->has_target) return 0;
    wc = &c->m->wcaps[sl->weapon];
    if (wc->cost < 0.45 || disc < 0.3) return 1;
    /* Abschuss mit der billigsten Waffe, die sicher reicht: kein Overkill */
    if (c->t_hp_est <= wc->burst_dmg) {
        int k;
        for (k = 0; k < BOT_WSLOTS; k++) {
            const bot_wslot *o = &c->own->slot[k];
            if (k == slot || o->weapon == BOT_NONE || o->weapon >= c->m->n_weapons || bot_slot_rounds(o, c->m) <= 0) continue;
            if (c->m->wcaps[o->weapon].cost < wc->cost && c->m->wcaps[o->weapon].usable) return 0; /* erst annaehern */
        }
    }
    /* gelenkt: Ziel nicht <= 2 s von Deckung (offenes Gelaende) */
    if (wc->guided) {
        double tv = bot_hypot2(c->tvel.x, c->tvel.z);
        if (bot_near_cover(c->m, c->tpos, bclamp(tv * 2.0 + 15.0, 20.0, 80.0))) return 0;
        /* erste Rakete fliegt noch und reicht schon fuer den Abschuss -> keine zweite hinterher */
        if (c->s->expensive_ticks > (int)c->tick && c->t_hp_est <= 1.2 * wc->burst_dmg) return 0;
    }
    return 1;
}

void bot_ammo_reload(bot_ctx *c, bot_cmd *out)
{
    bot_state *s = c->s;
    const bot_own *own = c->own;
    const bot_wslot *sl;
    int k, magsz;
    if (!(c->w->valid & BOT_W_OWN_WEAPONS)) return;
    /* Schusserkennung ueber den Bestand */
    for (k = 0; k < BOT_WSLOTS; k++) {
        double r = (double)bot_slot_rounds(&own->slot[k], c->m);
        if (r < s->prev_rounds[k]) {
            const bot_weapon_caps *wc = &c->m->wcaps[own->slot[k].weapon];
            if (k < 3) s->ctr.shots_main++; else s->ctr.shots_sub++;
            bot_wsel_shot(c, k); /* W815 Zaehler: Schuss nach Messtabelle (ohne Chance, Band) */
            if (wc->needs_scope || wc->indirect) s->snipe_shots++;
            if (wc->guided) { s->ctr.missiles_spent++; s->expensive_ticks = (int)c->tick + (int)(20.0 * bot_t_flight(wc, c->tdist)); }
        }
        s->prev_rounds[k] = r;
    }
    if (s->reload_cool > 0) { s->reload_cool--; return; }
    if (own->active_main < 0 || own->active_main > 2 || own->switching) return;
    sl = &own->slot[own->active_main];
    if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons) return;
    magsz = c->m->weapon[sl->weapon].mag;
    if (sl->mag <= 0 && sl->reserve > 0) {
        if (++s->reload_wait > c->m->vm.reload_ticks + 10) { /* Spiel laedt nicht selbst -> Magazin-Knopf */
            bot_cmd_set_button(out, BOT_BTN_MAGAZINE, 1);
            s->reload_wait = 0;
            s->reload_cool = 20;
        }
        return;
    }
    s->reload_wait = 0;
    /* in Ruhe (kein Ziel) ein fast leeres Magazin tauschen - nur disziplinierte Profile. W690: auch mit Ziel, solange kein Kontakt
     * besteht (Ziel verdeckt oder weit ausser Reichweite = "in Deckung nachladen"); das Ass schon unter 40 % statt 20 % - es
     * geht mit vollem Magazin in den naechsten Kontakt (Munition reicht ohnehin: Rest 95-99 % in den Laeufen) */
    if (s->prof.ammo_discipline >= 0.5 && sl->reserve > 0 && magsz > 0 &&
        (!c->has_target || !c->t_seen || c->tdist > 1.3 * c->m->wcaps[sl->weapon].r_max) &&
        sl->mag * (s->prof.model >= 2 ? 5 : 10) < magsz * 2) {
        bot_cmd_set_button(out, BOT_BTN_MAGAZINE, 1);
        s->reload_cool = 40;
    }
}
