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

/* W733: Lenkrakete in den sichtbaren Chaff-Schutz des Ziels (FUN_000CBAA0): kommt sie dem Ziel naeher als BOT_DECOY_R, solange VT+0x2FC > 0,
 * ist sie getaeuscht (Zielpunkt bis 50 m neben und 50 m unter dem Ziel, Wenderate 0,2 Grad je Tick) und endet meist vor dem Ziel im Boden.
 * Labor Aufstellung B: 21 % der Lenkraketen flogen in eine schon aktive Wolke. Schutz = Wurf (Leuchtkoerper 10 Ticks im Flug) bzw. Wolke
 * (bot_vt.chaff). 1 = Feuer jetzt sinnlos (der Schutz haelt, bis die Rakete auf 500 m heran ist). */
static int guided_into_chaff(const bot_ctx *c, const bot_weapon_caps *wc)
{
    int e = c->s->target;
    if (!wc->guided || wc->v_max_f < 1.0 || e < 0 || e >= BOT_MAX_VT || !(c->w->valid & BOT_W_VTS)) return 0;
    if (c->w->vt[e].chaff <= 0) return 0;
    return bot_guided_ticks(wc, bmax(c->tdist - BOT_DECOY_R, 0.0)) <= c->w->vt[e].chaff;
}

/* W733: kann die Lenkung des Spiels das Ziel halten (FUN_000CBAA0)? Die Rakete fliegt BOT_GUIDE_FREE Ticks geradeaus, dann dreht sie mit
 * hoechstens turn_yaw je Tick (Anlauf BOT_GUIDE_RAMP Ticks); faellt das Ziel aus dem Suchkegel (Gier), verliert sie es und fliegt geradeaus
 * weiter. Bedingung: Sichtlinien-Drehrate (Quergeschwindigkeit / Abstand) hoechstens die halbe Wenderate, und das Ziel wandert in der freien
 * Flugphase hoechstens um den halben Suchkegel. Labor Aufstellung B: DL-GM (0,2 Grad je Tick) auf 40-110 m verlor das Ziel nach 11-40 Ticks. */
static int guided_trackable(const bot_ctx *c, const bot_weapon_caps *wc)
{
    double nx, nz, vc, t0, d = bmax(c->tdist, 1.0);
    if (!wc->guided || wc->turn_yaw <= 0.0 || !c->has_target) return 1;
    nx = bot_sin(c->tbear);
    nz = bot_cos(c->tbear);
    vc = fabs(c->tvel.x * nz - c->tvel.z * nx); /* die Rakete fliegt auf das Ziel zu - es dreht nur seine Querfahrt die Sichtlinie */
    if (vc / d > 0.5 * wc->turn_yaw / BOT_TICK_S) return 0;
    t0 = (double)(BOT_GUIDE_FREE + BOT_GUIDE_RAMP / 2) * BOT_TICK_S;
    return vc * t0 / d <= 0.5 * wc->seeker_cone;
}

/* W730: Waffe trifft im Spiel nur unter Lock: Steilfeuer, wenn das Spiel das Rohr legt (vm.aim_rmax) - ohne Lock zielt es auf Augenknoten +
 * Strahl x Reichweite und schiesst den festen Bogen auf r_max (FUN_000B8B00/FUN_000CCB30 Fall 0/4; Lauf S21: 72 von 72 Haubitzen-Granaten
 * ohne Lock, Abschuss-Nick 0,76-0,82 rad bei Arm 0,20-0,61, Granate endet 1,79-1,93 km vom Schuetzen - Ziele lagen 0,84-1,97 km entfernt). Unter Lock
 * loest das Spiel den hohen Ast auf den Zielknoten. Gelenkte Waffen haben ihre eigene Regel (guided). Nur mit Lock-Daten im Weltbild. */
static int lock_needed(const bot_ctx *c, const bot_weapon_caps *wc)
{
    return wc->indirect && c->m->vm.aim_rmax && (c->w->valid & BOT_W_OWN_LOCK);
}

/* W717: kann die Waffe in dieser Lage ueberhaupt schiessen? Dieselben Bedingungen wie die Feuerregel (want_fire/bot_fire_decide),
 * damit die Waffenwahl keine Waffe haelt, die das Feuer dauerhaft sperrt (Nutzer-Log 4.12.: Godlike-Bots mit Lenkrakete ohne Lock bzw.
 * Scharfschuetzengewehr, auf das ein Gegner aufgeschaltet war - Kontakt ohne Schuss, Grund "lock"/"fernrohr"): gelenkt ohne
 * erreichbaren Lock, Zielfernrohr nicht moeglich (gelockt -> in Bewegung bleiben, zu nah, Rueckzug, Rekrut ohne Stellung), teurer Schuss
 * lohnt gerade nicht (bot_ammo_worth: Lenkrakete auf Ziel nahe Deckung, Overkill - Lauf W717 M_G2N: Godlike hielt den Abstand der Rakete) */
static int slot_ready(const bot_ctx *c, int k, const bot_weapon_caps *wc)
{
    const bot_state *s = c->s;
    /* W730: Steilfeuer legt im Spiel nur der Lock aufs Ziel (lock_needed) - ein ungesehenes Ziel ohne Lock laesst sich nicht aufschalten */
    if (c->has_target && !c->t_seen && lock_needed(c, wc) && !(c->own->lock_target == s->target)) return 0;
    if (!c->has_target || !c->t_seen) return 1;
    if (!bot_ammo_worth(c, k)) return 0;
    if ((wc->guided || lock_needed(c, wc)) && bot_lock_wait_over(c)) return 0;
    if (!guided_trackable(c, wc)) return 0; /* W733: Lenkung kann das Ziel nicht halten */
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

/* W805 (Lueckenliste #8): Faktor fuer den erwarteten Schaden einer Flaechenwaffe (Wirkradius aus dem Waffensatz) durch weitere bekannte Gegner
 * um das Ziel - jeder nimmt area_share (FUN_000CF8F0/FUN_000D52A0); wie die Zielwahl (W800) hoechstens 3, je Nachbar mit der halben
 * Wahrscheinlichkeit des Ziels (er steht bis zu area_reach daneben), nach Stufe u (bot_area_use). 1 = keine Flaeche oder keine Nachbarn. */
double bot_area_group(const bot_ctx *c, const bot_weapon_caps *wc, double u)
{
    int j, n = 0;
    if (!wc || wc->burst_r <= 0.0 || u <= 0.0 || !c->has_target || c->s->target < 0 || c->s->target >= BOT_MAX_VT) return 1.0;
    for (j = 0; j < BOT_MAX_VT; j++)
        if (j != c->s->target && c->w->vt[j].present && c->w->vt[j].alive && bot_enemy(c, j) && (c->s->known & (1u << j)) &&
            dist2d(c->w->vt[j].pos, c->tpos) < wc->area_reach)
            n++;
    return 1.0 + 0.5 * bclamp(u, 0.0, 1.0) * wc->area_share * (double)(n > 3 ? 3 : n);
}

/* W921 Block 3 (EVNG): andere Waffe derselben Gruppe (Haupt 0-2 / Neben 3-5) ist eine Lenkwaffe mit Munition */
static int group_has_guided(const bot_ctx *c, int k)
{
    int i, base = k < 3 ? 0 : 3;
    for (i = base; i < base + 3; i++) {
        const bot_wslot *sl = &c->own->slot[i];
        if (i != k && sl->weapon != BOT_NONE && sl->weapon < c->m->n_weapons && c->m->wcaps[sl->weapon].guided && bot_slot_rounds(sl, c->m) > 0) return 1;
    }
    return 0;
}

static double slot_value(const bot_ctx *c, int k)
{
    const bot_wslot *sl = &c->own->slot[k];
    const bot_weapon_caps *wc;
    double v, f, d;
    if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons) return -1.0;
    wc = &c->m->wcaps[sl->weapon];
    if (!bot_wcaps_firable(wc)) return -1.0; /* W803: Waffe ohne Magazin - want_fire schiesst sie nie (sl->mag <= 0), nicht aktiv schalten */
    f = bot_ammo_factor(c, k);
    if (f <= 0.0) return -1.0;
    if (!c->has_target) return wc->dps * bmin(wc->r_eff, 800.0) / 800.0 * f * (1.0 - 0.3 * wc->cost);
    d = c->tdist;
    /* W733: Ziel naeher als die Mindestentfernung - die Waffe kann jetzt nicht wirken, nicht waehlen (Labor M: bei leerem MG-Magazin wechselte der
     * Bot auf 240 m kurz zu den Mehrfachraketen, das Spiel schoss die Salve noch, waehrend VT+0xFB das MG meldete - 12 Raketen ueber das Ziel) */
    if (d < wc->r_min) return -1.0;
    /* W800: erwarteter Schaden mit Flaechenwirkung (Wirkradius, Mindestschaden und Faecher aus dem Waffensatz; je Stufe dosiert) - eine
     * Flaechenwaffe zaehlt naheliegende Einschlaege mit dem Mindestschaden, nicht mit dem vollen */
    {
        double frac, u = bot_area_use(&c->s->prof);
        double ph = bot_p_hit_u(wc, d, 6.0, c->s->prof.lead, 0.0, 0.0, c->tcaps->radius, u, &frac);
        frac = bot_wsel_frac(c, wc, d, ph, frac); /* W815: Trefferchance nach Messtabelle (Anteil w_wsel), Lenkwaffe gegen wahrgenommenen Chaff */
        v = wc->dps * frac * f * bot_area_group(c, wc, u); /* W805 (Lueckenliste #8): Flaeche auch auf weitere Gegner um das Ziel */
    }
    if (c->s->prof.model >= 1) { /* W691: MG nach Lage (Kanonengranaten werden ausgewichen) */
        double ev = evadable(c, wc, d);
        /* W921 (LOC_BOT_AI §53): die Messtabelle (W815) enthaelt das Ausweichen der Gegner schon (gemessen gegen Bots, die Granaten ausweichen) - der
         * Abschlag gilt nur noch fuer den Modellanteil der Trefferchance (1 - w_wsel). Vorher doppelt: die Kanone lag gegen die Lenkrakete auch auf
         * 300 m bei x 0,4 und die Wahl blieb bei der Rakete (Labor W921: Hauptwaffen-Rakete unter 800 m 0 von 46 Treffern, Kanone dort 11-25 %).
         * W921 Block 3 (EVNG): nur, wenn in derselben Waffengruppe eine Lenkwaffe die Alternative ist (dort lag die doppelte Zaehlung: Kanone gegen
         * Lenkrakete); gegen MG/Gewehr in der Gruppe bleibt der Abschlag wie bisher. Die Fassung fuer jede Waffe (EVTAB) ist verworfen (W938, §54). */
        double q = group_has_guided(c, k) ? bot_w921_use(c->s, BOT_W921_EVNG) : 0.0, u = bot_wsel_use(&c->s->prof);
        if (q > 0.0 && u > 0.0 && bot_wsel_ptab(wc, d, !wc->needs_scope, 0) >= 0.0) ev *= 1.0 - q * u;
        v *= 1.0 - ev;
    }
    if (!bot_ammo_worth(c, k)) v *= 0.1;
    if (!c->t_seen && !wc->indirect) v *= 0.3;
    if (bot_ammo_worth(c, k) && !slot_ready(c, k, wc)) v *= 0.15; /* W717 (lohnt nicht: oben schon x 0,1) */
    /* W808: Fernrohr-Waffe in der Scharfschuetzen-Absicht nur am Stellungspunkt (dort haelt der Bot fuer das Fernrohr, bot_fire_decide) - auf dem Weg
     * dorthin feuert sie nie (Halt "fernrohr"). Testfolge Mensch M2: VT 13 (Fernrohr-Gewehr + Kanone) hielt das Gewehr 1558-2529 Ticks je Partie
     * und schoss einmal; jetzt traegt unterwegs die Kanone. Nur die Waffenwahl - slot_ready (Taktik, Stellungswahl) bleibt unveraendert. */
    else if (wc->needs_scope && c->s->intent == BOT_INT_SNIPE && c->has_target && c->t_seen && fabs(c->speed) >= 2.0 &&
             (c->s->snipe_reloc_until > (int)c->tick || dist2d(c->own->pos, c->s->goal) >= 40.0))
        v *= 0.02; /* schiesst unterwegs nie - jede andere Waffe mit Wirkung geht vor */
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

/* W699/W685 Toleranzkegel der Feuerfreigabe (rad): ganze Zielbreite (+ Splitter/Flaeche, halbe Streuung, 1 m) auf Zieldistanz, Rekrut doppelt,
 * mit Munitionsueberschuss bis 1,8-fach (Druckfeuer). */
static double aim_cone(bot_ctx *c, const bot_weapon_caps *wc, int k)
{
    const bot_profile *p = &c->s->prof;
    double d = bmax(c->tdist, 10.0);
    /* W800: Flaechenwaffe mit Wirkradius aus dem Waffensatz - Kegel bis zur Reichweite der Flaeche (je Stufe) */
    double ar = wc->area ? 0.7 * wc->area_radius : 0.0, u = bot_area_use(p);
    double lim;
    if (wc->burst_r > 0.0 && u > 0.0) ar += u * bmax(wc->area_reach - ar, 0.0);
    lim = (bmin(c->tcaps->radius, 6.0) + ar + 0.5 * d * wc->spread + 1.0) / d;
    /* W808 geprueft, beim Merge (W813) weggelassen: Einzelschuss-Waffen ohne Druckfeuer-Aufweitung mit Kegel je Stufe (Profil aim_gate) - freie
     * Fernschuesse ab 400 m blieben gleich (45 -> 44 Schuss, je 1 Treffer), Turnier im Rauschen (LOC_BOT_AI §39) */
    if (p->model == 0) lim *= 2.0;
    lim *= 1.0 + 0.8 * bot_ammo_surplus(c, k);
    return bmax(lim, 0.012);
}

/* W801 (#237): Direktfeuer bei Hoehenunterschied. Das Spiel legt das Rohr selbst (FUN_0008E2B0: je Tick hoechstens Waffe+0x14 auf die Loesung,
 * nach dem Waffenwechsel aus der Wechselstellung ~0) - der Schuss verlaesst die Muendung mit shot_pitch, nicht mit dem Arm. In der Ebene liegt
 * die Loesung nahe 0, am Hang um den Hoehenwinkel daneben: die ersten Schuesse jedes Feuerstosses und fast jeder Einzelschuss langsamer Kanonen
 * schlugen im Hang vor dem Ziel ein (Labor K_m12, bergauf 33 % Bodenschuesse). Freigabe erst, wenn der Abschuss-Nick auf Zieldistanz im
 * Toleranzkegel der Bahn zum Zielknoten liegt, die Bahn mit diesem Nick nicht vor dem Ziel im Gelaende endet und die Muendung den Zielknoten sieht (das Auge liegt 3-8 m hoeher; an einer Kante sah
 * es das Ziel knapp, die Linie von der Muendung schnitt den Hang). Rekrut: doppelte Toleranz, Muendung in 30 % der Sekunden
 * ungeprueft - ein Anfaenger haelt gelegentlich in die Kante, nicht dauernd. Nur Gelaende und eigenes Rohr: kein Wissen ueber das Ziel
 * ausser der wahrgenommenen Lage (W735). Nick-Toleranz ohne die Druckfeuer-Aufweitung des Seitenkegels: am Hang liegt der Boden dicht unter der
 * Bahn, schon 0,02-0,035 rad zu tief schlugen auf 400-600 m im Hang ein (Labor K_m12 mit Seitenkegel). Rueckgabe 0 = halten. */
/* W801: endet die Bahn mit dem Nick th (Muendung, Bodentempo v, Abfall g) vor dem Ziel im Gelaende? Abtastung im Rasterschritt der KI bis eine
 * Zielbreite vor das Ziel; nur Hoehenraster (Ebenenkarten: Muendungslinie bot_los). 1 = frei. */
static int arc_clear(const bot_ctx *c, double mh, double th, double v, double g)
{
    const bot_map *m = c->m;
    double d = c->tdist, ux, uz, step, x, ct = bot_cos(th), tt = bot_sin(th) / bmax(ct, 1e-3), y0 = c->own->pos.y + mh;
    if (!(m->valid & BOT_M_HEIGHT) || (m->valid & BOT_M_LAYERS) || d < 20.0) return 1;
    ux = (c->tpos.x - c->own->pos.x) / d;
    uz = (c->tpos.z - c->own->pos.z) / d;
    step = bclamp(m->h_cell * 0.5, 8.0, 25.0);
    for (x = step; x < d - bmax(c->tcaps->radius, step); x += step) {
        double y = y0 + x * tt - (g > 0.0 ? g * x * x / (2.0 * v * v * ct * ct) : 0.0);
        if (bot_ground(m, c->own->pos.x + ux * x, c->own->pos.z + uz * x) > y) return 0;
    }
    return 1;
}

static int slope_clear(bot_ctx *c, const bot_weapon_caps *wc, int k)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    int sub = k >= 3, clear;
    double mh = c->me->muzzle_h[sub];
    if (!(p->feat & BOT_F_SLOPE) || wc->indirect || wc->guided || wc->melee || wc->area) return 1;
    if (c->own->shot_pitch_ok && wc->aim_flat && wc->v_proj > 1.0) {
        double d = bmax(c->tdist, 10.0), dy = c->tpos.y + c->tcaps->aim_h - (c->own->pos.y + mh), need = bot_atan2(dy, d);
        double lim = (bmin(c->tcaps->radius, 6.0) + 0.5 * d * wc->spread + 1.0) / d * (p->model == 0 ? 2.0 : 1.0);
        if (wc->gravity > 0.05 && !bot_ballistic_pitch(wc->v_proj, wc->gravity, d, dy, 0, &need)) need = bot_atan2(dy, d);
        if (fabs(c->own->shot_pitch[sub] - need) > lim) {
            s->ctr.holds_fire++;
            s->ctr.sl_brl++;
            return hold(c, BOT_HOLD_AIM);
        }
    }
    /* Muendung sieht den Zielknoten (auch Gebaeude/Hindernisse); mit Rohr des Spiels zusaetzlich die Bahn selbst mit dem unteren Rand der
     * Waffenstreuung: streift die Linie den Hang (Labor: 0-3 m Luft), schlugen schon 0,006-0,02 rad zu tief vor dem Ziel ein */
    clear = bot_los(c->m, c->own->pos, mh, c->tpos, c->tcaps->aim_h);
    if (clear && c->own->shot_pitch_ok && wc->aim_flat && wc->v_proj > 1.0)
        clear = arc_clear(c, mh, c->own->shot_pitch[sub] - 0.5 * wc->spread, wc->v_proj, wc->gravity);
    if (!clear) {
        if (p->model == 0 && bot_rand01(s->seed, c->tick / 20, s->platz, BR_SLOPE) < 0.3) {
            s->ctr.sl_rk++;
            return 1;
        }
        s->ctr.holds_fire++;
        s->ctr.sl_los++;
        return hold(c, BOT_HOLD_PHIT);
    }
    return 1;
}

/* Feuerentscheidung fuer einen Slot; 1 = Abzug halten */
static int want_fire(bot_ctx *c, int k, double aim_err, double lead, double vcross, int locked)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    const bot_wslot *sl = &c->own->slot[k];
    const bot_weapon_caps *wc;
    double ph, thr, en = (c->w->valid & BOT_W_OWN_ENERGY) && c->own->energy_max > 0.0 ? c->own->energy / c->own->energy_max : 1.0;
    /* W805: Nahkampfwaffe (Magazin 0, Energie) - eigene Freigabe (bot_melee.c, LOC_BOT_AI §36) */
    if (sl->weapon != BOT_NONE && sl->weapon < c->m->n_weapons && c->m->wcaps[sl->weapon].melee) return bot_melee_want(c, k);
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
    /* W733: Lenkrakete nicht in eine aktive Chaff-Wolke und nicht, wenn die Lenkung das Ziel nicht halten kann (Trefferchance 0) */
    if (wc->guided && guided_into_chaff(c, wc)) { s->ctr.holds_fire++; s->ctr.gm_chaff++; return hold(c, BOT_HOLD_PHIT); }
    if (wc->guided && !guided_trackable(c, wc)) { s->ctr.holds_fire++; s->ctr.gm_track++; return hold(c, BOT_HOLD_PHIT); }
    /* W733: die Rakete fliegt vom Abschusspunkt (Muendung, je Typ tiefer als das Auge) 11 Ticks geradeaus und verfolgt dann den Zielknoten -
     * eine Kuppe zwischen Muendung und Zielknoten faengt sie ab, auch wenn das Auge (Lock) das Ziel sieht */
    if (wc->guided && wc->turn_yaw > 0.0 && !bot_los(c->m, c->own->pos, c->me->muzzle_h[k >= 3 ? 1 : 0], c->tpos, c->tcaps->aim_h)) {
        s->ctr.holds_fire++;
        s->ctr.gm_los++;
        return hold(c, BOT_HOLD_PHIT);
    }
    if (lock_needed(c, wc) && !locked) return hold(c, BOT_HOLD_NOLOCK); /* W730: Steilfeuer nur unter Lock */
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
        double e = fabs(bot_wrap(c->own->aim_yaw - c->aim_yaw));
        if (e > aim_cone(c, wc, k)) {
            double rel = bot_wrap(c->aim_yaw - c->own->hull_yaw), rng = c->me->arm_range > 0.1 ? c->me->arm_range : 2.0;
            double dh = s->hull_prev_tick == (int)c->tick - 1 ? fabs(bot_wrap(c->own->hull_yaw - s->hull_prev)) : 0.0;
            s->ctr.arm_why[fabs(rel) > rng ? 0 : (dh > 0.01 ? 1 : (c->tick - s->target_since < 20 ? 2 : 3))]++;
            if (fabs(rel) > rng) { /* W918 Block 7 Kennzahl: Ziel ausserhalb des Armbereichs je Absicht, in Fahrt, beim Ausrichten im Stand */
                if (s->intent >= 0 && s->intent < BOT_INT_COUNT) s->ctr.aw_int[s->intent]++;
                s->ctr.aw_mov += c->speed >= 1.0;
                s->ctr.aw_face += c->want_face < 9.0;
            }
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
    if (!slope_clear(c, wc, k)) return 0; /* W801: Rohr auf dem Ziel-Nick, Muendung sieht das Ziel - mit und ohne Lock */
    /* Ausweich-Reserve: Gauss/Railgun nur, wenn gerade nicht gelockt (Ass/Veteran) */
    if (wc->energy_req >= 0.85 && !wc->melee && p->energy_discipline > 0.2 && (c->w->valid & BOT_W_OWN_LOCKED_BY) && c->own->locked_by) return hold(c, BOT_HOLD_ENERGY);
    if (!bot_ammo_worth(c, k)) { s->ctr.holds_fire++; return hold(c, BOT_HOLD_WORTH); }
    /* W815: Schuss ohne realistische Chance (Messtabelle) halten, wenn eine bessere Gelegenheit absehbar ist (Lock, Annaeherung) - begrenzt (bot_wsel.c) */
    if (bot_wsel_hold(c, k, wc, locked)) { s->ctr.holds_fire++; return hold(c, BOT_HOLD_PHIT); }
    ph = bot_p_hit_u(wc, c->tdist, vcross, lead, aim_err, c->speed, c->tcaps->radius, bot_area_use(p), NULL); /* W800: Flaeche je Stufe */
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

/* W921 DIAG: Kontakt-Ticks ohne Abzug je Haltegrund, ohne Lock [0] / gelockt [1] (nur Ausgabe im Labor, LOC_BOT_AI §53) */
static uint32_t w921_kh[BOT_MAX_VT][2][BOT_FS_COUNT];
const uint32_t *bot_w921_khold(int platz, int locked)
{
    return platz >= 0 && platz < BOT_MAX_VT ? w921_kh[platz][locked ? 1 : 0] : NULL;
}
static void w921_kcount(const bot_ctx *c, int contact, int locked, int why)
{
    if (contact && c->s->platz >= 0 && c->s->platz < BOT_MAX_VT && why >= 0 && why < BOT_FS_COUNT) w921_kh[c->s->platz][locked ? 1 : 0][why]++;
}

void bot_fire_decide(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    const bot_vehicle_model *vm = &c->m->vm;
    const bot_weapon_caps *wm = 0;
    double lead, t, aim_err, vcross, lx, lz, nx, nz, dy;
    int locked, k, wslot = 0, seek, contact = 0;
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
            contact = 1; /* W921 DIAG */
            if (s->first_contact < 0) { /* W696: erster Kontakt dieses Lebens */
                s->first_contact = (int)c->tick;
                s->ctr.first_sum += (uint32_t)(c->tick - s->run_since);
                s->ctr.first_n++;
                s->ctr.mar_cpath += (uint32_t)(s->mar_path + 0.5); /* W732 Kennzahl: Fahrweg / Luftlinie bis zum Kontakt */
                s->ctr.mar_cline += (uint32_t)(bot_hypot2(c->own->pos.x - s->run_x, c->own->pos.z - s->run_z) + 0.5);
                s->ctr.mar_cn++;
                { /* W814 Kennzahl: Verbuendete in 400 m beim ersten Kontakt (gemeinsam ankommen statt einzeln) */
                    int j, na = 0;
                    for (j = 0; j < BOT_MAX_VT; j++)
                        if (bot_ally(c, j) && dist2d(c->w->vt[j].pos, c->own->pos) <= 400.0) na++;
                    s->ctr.ap_c_ally += (uint32_t)na;
                    if (!na) s->ctr.ap_c_alone++;
                    if (s->ctr.rsp_lives <= 1) { s->ctr.ap_c0_sum += (uint32_t)(c->tick - s->run_since); s->ctr.ap_c0_n++; }
                }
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
    /* W730: Steilfeuer, das nur unter Lock trifft, sucht den Lock immer auf der Zielmitte (kein freier Vorhalt) */
    /* W808 geprueft und verworfen: Vorhalt nach Ablauf der Lock-Wartezeit statt Zielmitte (in der Ersatzwelt S73 quer 300 m frei 0 -> 91 %). Im Spiel
     * kam der Lock dann nicht wieder (der Kandidat braucht das Fadenkreuz auf der Mitte): Testfolge Mensch Godlike gelockt 39 -> 18 % der MG-Schuesse,
     * freies MG 9 % Treffer, je Geschoss 47 -> 20 % (LOC_BOT_AI §39). Die Mitte haelt die Lock-Suche auch nach der Wartezeit offen. */
    if ((p->feat & BOT_F_LOCKFIRE) && vm->lock_fire && !locked && (c->w->valid & BOT_W_OWN_LOCK) && wm &&
        (lock_needed(c, wm) || (!wm->indirect && !wm->needs_scope && !((p->feat & BOT_F_LEADFREE) && vm->lock_lead < 0.2 && c->lead_m > 4.0)))) {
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
        seek = c->want_lock && !locked && !bot_lock_wait_over(c);
        c->aim_pitch = seek ? c->t_elev : bot_atan2(dy, bmax(c->tdist, 1.0));
    }
    if (wm && lock_needed(c, wm)) {
        /* W730: Steilfeuer, wenn das Spiel das Rohr legt: unter Lock loest es den hohen Ast auf den Zielknoten selbst - der Arm bleibt auf dem
         * Lock-Strahl (Augenknoten -> Zielknoten), damit der Kandidat kommt bzw. nach einem Verlust wiederkommt. Die eigene Elevation (unten)
         * wirkte im Spiel nicht: ohne Lock schoss es fest auf r_max */
        c->aim_pitch = c->t_elev;
        s->arty_pitch = c->t_elev;
    } else if (wm && wm->indirect) {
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
    } else if (seek && vm->lock_fire) {
        /* W730: Lock-Suche (Direktfeuer wartet auf den Lock) bleibt auf dem Lock-Strahl - vorher ueberschrieb die Rohr-Elevation (unten) den
         * Strahl fuer jede Waffe mit Abfall (alle Kanonen, g 1 m/s^2), der Arm stand 0,01-0,02 rad neben dem Kegel-Mittelpunkt */
    } else if (wm && vm->aim_rmax && wm->aim_flat && wm->v_aim > 1.0) {
        /* W730 freies Direktfeuer, wenn das Spiel das Rohr legt: Strahl so, dass die flache Bahn zum Zielpunkt (Auge + Strahl x r_max) durch das
         * Ziel geht (bot_aim_ray_pitch); vorher Arm = Rohr Muendung -> Ziel + Abfall, das Spiel schoss damit um (d / r_max) x (Auge - Muendung)
         * + Durchhang zu hoch */
        double pitch, lim = fabs(vm->aim_y_per_unit) * vm->lever_max;
        if (bot_aim_ray_pitch(wm->v_aim, wm->gravity, wm->r_max, c->me->eye_h - c->me->muzzle_h[wslot >= 3 ? 1 : 0], bmax(c->tdist, 1.0), dy,
                              lim > 0.05 ? lim : 0.78, &pitch))
            c->aim_pitch = pitch;
    } else if (wm && wm->gravity > 0.05 && wm->v_proj > 1.0) {
        double pitch;
        if (bot_ballistic_pitch(wm->v_proj, wm->gravity, c->tdist, dy, 0, &pitch)) c->aim_pitch = pitch;
    }
    c->aim_valid = 1;
    if (c->tick < s->react_until) { s->ctr.fstate[BOT_FS_REACT]++; w921_kcount(c, contact, locked, BOT_FS_REACT); return; }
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
        w921_kcount(c, contact, locked, wm && c->tdist <= wm->r_max ? BOT_HOLD_FLANK : BOT_HOLD_RANGE);
        return;
    }
    if (s->burst_pause > 0) { s->burst_pause--; s->ctr.fstate[BOT_FS_BURST]++; w921_kcount(c, contact, locked, BOT_FS_BURST); return; }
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
        w921_kcount(c, contact, locked, (c->fire_main || c->fire_sub) ? BOT_FS_FIRE : why);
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
