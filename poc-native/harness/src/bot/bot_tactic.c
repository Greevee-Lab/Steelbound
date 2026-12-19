/* bot_tactic.c - W661 BOT-AI: Taktik. Utility-Wahl alle 0,5 s (gestaffelt): Ziel, Absicht, Bewegungsziel.
 *
 * Gefechtsmodell (LOC_BOTS_VERHALTEN.md §4): Kandidaten = Distanzband x Winkel zur Nase des Ziels; Bewertung
 *   score = w_aggr * dmg(eigen -> Ziel)/LP_Ziel - (1 + Angst) * dmg(Ziel -> eigen)/LP_eigen * Totwinkel-Faktor
 *           - Reiseweg - Gedraenge
 * Daraus entstehen ohne VT-/Waffen-Sonderregeln: Kiting (Band zwischen beiden r_eff), Umkreisen im toten Winkel
 * (schneller VT: omega = v/r > Drehrate des Ziels), Frontal halten (viele LP, wenig Angst). Rollen/Archetypen
 * sind nur Startgewichte. Profile skalieren das Modell (§4.3): Rekrut einfach, Veteran voll, Ass voll + Vorhalt.
 * Weitere Absichten: Deckung, Rueckzug, Begleiten, Basis, Container, Artillerie-Stellung, Scharfschuetzen-Stellung,
 * Suchen. Kein Pulk: Kandidaten nahe Verbuendeten werden abgewertet. */
#include "bot_internal.h"
/* W699: Ass-Taktikbausteine (Lagebild, Feuer buendeln, Schwaechen voll, schnelles Weben, Rumpf frueh zum Ziel) als eigenes
 * Verhaltensbit, damit das Labor sie im selben Gefecht A/B pruefen kann (Ass verlor gegen Veteranen: weniger Schaden, mehr Tode je
 * Gefechtsminute, auch vor W699) */
#define ACETAC(pp) ((pp)->model >= 2 && ((pp)->feat & BOT_F_ACETAC))

#define TACTIC_TICKS 10

/* Archetyp-Startgewichte (Prior, §3.2): Angst-Faktor, Rueckzug-Faktor, Flankenneigung */
typedef struct { double fear, retreat, flank, aggr; } at_prior;
static const at_prior AT_PRIOR[BOT_AT_COUNT] = {
    /* SCOUT   */ { 1.6, 1.8, 1.0, 0.8 },
    /* LIGHT   */ { 1.4, 1.6, 1.0, 1.0 },
    /* BASIC   */ { 1.0, 1.0, 0.5, 1.0 },
    /* MEDIUM  */ { 0.9, 0.9, 0.4, 1.1 },
    /* MELEE   */ { 0.9, 1.0, 0.9, 1.3 },
    /* ASSAULT */ { 0.6, 0.6, 0.4, 1.3 },
    /* SNIPER  */ { 1.5, 1.4, 0.2, 0.9 },
    /* SUPPORT */ { 1.5, 1.3, 0.1, 0.8 },
    /* FORTRESS*/ { 0.5, 0.6, 0.0, 1.0 },
};

/* W804: Flanken-Gewicht wie in der Stellungswahl (Profil x Archetyp) - Bedrohungsbild rechnet den toten Winkel des Gegners damit ein */
double bot_flank_w(const bot_ctx *c)
{
    return bclamp(c->s->prof.w_flank * AT_PRIOR[c->me->archetype].flank * 1.2, 0.0, 1.0);
}

int bot_slot_rounds(const bot_wslot *sl, const bot_map *m)
{
    int mag;
    if (sl->weapon == BOT_NONE || sl->weapon >= m->n_weapons) return 0;
    mag = m->weapon[sl->weapon].mag;
    return sl->mag + sl->reserve * (mag > 0 ? mag : 1);
}

/* Erwarteter Schaden je Sekunde von att auf tgt bei Distanz d (§4.1). slots == NULL: Vorannahme (prior). */
double bot_dmg_rate(const bot_map *m, const bot_vt_caps *att, const bot_wslot *slots, int n_slots,
                    const bot_vt_caps *tgt, double d, double v_cross, double lead, int seen)
{
    return bot_dmg_rate_u(m, att, slots, n_slots, tgt, d, v_cross, lead, seen, 0.0);
}

/* W800: u = Flaechenwirkung nach Stufe (bot_area_use). Der eigene Schaden (Stellungswahl, Deckungsregel) rechnet mit der Flaeche der eigenen
 * Stufe; die Bedrohung durch Gegner (enemy_dmg) bleibt bei der alten Annahme (u 0) - Bedrohung je Gegnerwaffe ist Schritt "Lage" der
 * Bot-Reihe (Labor A: mit oder ohne Flaeche in der Bedrohung praktisch dieselben Partien) */
double bot_dmg_rate_u(const bot_map *m, const bot_vt_caps *att, const bot_wslot *slots, int n_slots,
                      const bot_vt_caps *tgt, double d, double v_cross, double lead, int seen, double u)
{
    double best_main = 0.0, best_sub = 0.0;
    int k;
    if (!slots) {
        double p;
        if (!seen) return 0.0;
        if (d <= att->prior_reff) p = 0.7;
        else if (d >= att->prior_rmax) p = 0.0;
        else p = 0.7 * (1.0 - (d - att->prior_reff) / bmax(att->prior_rmax - att->prior_reff, 1.0));
        return att->prior_dps * p * (1.0 - bclamp(v_cross / 60.0, 0.0, 0.5));
    }
    for (k = 0; k < n_slots; k++) {
        const bot_wslot *sl = &slots[k];
        const bot_weapon_caps *wc;
        double r;
        if (sl->weapon == BOT_NONE || sl->weapon >= m->n_weapons) continue;
        if (sl->mag <= 0 && sl->reserve <= 0) continue;
        wc = &m->wcaps[sl->weapon];
        if (!wc->usable || (!seen && !wc->indirect)) continue;
        /* W800: Schadensrate mit Flaechenwirkung je Stufe (in der Flaeche nur der Mindestschaden) */
        bot_p_hit_u(wc, d, v_cross, lead, 0.0, 0.0, tgt->radius, u, &r);
        r *= wc->dps;
        if (k < 3) { if (r > best_main) best_main = r; }
        else if (r > best_sub) best_sub = r;
    }
    return best_main + best_sub;
}

/* Gegner-Schaden auf uns: beobachtete Waffe, sonst Vorannahme seines Typs (Fairness §6); W804: Rechnung in bot_threat.c */
static double enemy_dmg(const bot_ctx *c, int e, double d, double v_cross)
{
    return bot_enemy_dmg_u(c, e, d, v_cross, 0.0);
}

static double hp_frac(const bot_ctx *c)
{
    if (!(c->w->valid & BOT_W_OWN_HP) || c->own->hp_max <= 0.0) return 1.0;
    return bclamp(c->own->hp / c->own->hp_max, 0.0, 1.0);
}

static void fill_target(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_vt *t;
    int e = s->target;
    c->has_target = 0;
    if (e < 0 || e >= BOT_MAX_VT || !bot_enemy(c, e)) return;
    if (!(s->known & (1u << e)) && c->tick - s->last_seen_tick[e] > 80) return;
    t = &c->w->vt[e];
    c->has_target = 1;
    c->tpos = (s->known & (1u << e)) ? t->pos : s->last_seen[e];
    if (s->known & (1u << e)) c->tvel = t->vel;
    else c->tvel.x = c->tvel.y = c->tvel.z = 0.0; /* W696: nicht mehr gesehen -> keine Live-Geschwindigkeit (fair) */
    c->tyaw = t->hull_yaw;
    c->tcaps = &c->m->vcaps[t->type];
    c->tdist = dist2d(c->own->pos, c->tpos);
    c->tbear = bearing(c->own->pos, c->tpos);
    c->t_seen = (s->seen >> e) & 1;
    if ((c->w->valid & BOT_W_VT_HP) && t->hp_max > 0.0) /* grob in Vierteln (Fairness) */
        c->t_hp_est = c->tcaps->hp * bmax(0.25, -floor(-t->hp / t->hp_max * 4.0) / 4.0); /* Typ bekannt -> Hoechst-LP */
    else c->t_hp_est = c->tcaps->hp;
    c->t_firing_at_me = ((c->w->valid & BOT_W_OWN_LOCKED_BY) && (c->own->locked_by >> e) & 1) ||
                        ((c->w->valid & BOT_W_OWN_ATTACKER) && c->own->last_attacker == e);
    if (!c->t_firing_at_me && (c->w->valid & BOT_W_VT_FIRING) && t->firing && (c->w->valid & BOT_W_VT_AIM))
        c->t_firing_at_me = fabs(bot_wrap(bearing(t->pos, c->own->pos) - t->aim_yaw)) < 0.15;
}

/* W690: Schwaechen eines Gegners als Faktor auf seine Zieldistanz (< 1 = lohnender), nur Beobachtbares: LP grob in Vierteln
 * (wie die Anzeige), ich stehe in seinem Ruecken (ausserhalb seines Waffenarms), er zielt auf einen Verbuendeten (abgelenkt),
 * er steht im Wasser (langsam, kein Seitenschritt), er steht frei (keine Deckung in der Naehe). Veteran halb, Ass voll, Rekrut nie. */
static double weakness(const bot_ctx *c, int i)
{
    const bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    const bot_vt *v = &c->w->vt[i];
    const bot_vt_caps *vc = &c->m->vcaps[v->type];
    double f = 1.0, wgt = ACETAC(p) ? 1.0 : (p->model >= 1 ? 0.5 : 0.0), hpq;
    if (wgt <= 0.0) return 1.0;
    if ((c->w->valid & BOT_W_VT_HP) && v->hp_max > 0.0 && !c->thr.valid) { /* W804: mit Bedrohungsbild zaehlen die LP in der Zeit bis zum Abschuss */
        hpq = bmax(0.25, -floor(-v->hp / v->hp_max * 4.0) / 4.0);
        f *= 1.0 - 0.45 * wgt * (1.0 - hpq);            /* 1/4 LP: x0,66 (Ass) */
    }
    if (fabs(bot_wrap(bearing(v->pos, c->own->pos) - v->hull_yaw)) > vc->arm_range + 0.1)
        f *= 1.0 - 0.25 * wgt;                           /* sein Arm erreicht mich nicht */
    if (c->w->valid & BOT_W_VT_AIM) {
        int j;
        for (j = 0; j < BOT_MAX_VT; j++) {
            const bot_vt *a = &c->w->vt[j];
            double da;
            if (j == s->platz || !bot_ally(c, j)) continue;
            da = dist2d(v->pos, a->pos);
            if (da < 900.0 && fabs(bot_wrap(bearing(v->pos, a->pos) - v->aim_yaw)) < 0.06 + 4.0 / bmax(da, 10.0)) {
                f *= 1.0 - 0.2 * wgt;                    /* zielt auf einen Verbuendeten, nicht auf mich */
                break;
            }
        }
    }
    if ((c->m->valid & BOT_M_WATER) && c->m->water_level - v->pos.y > 1.0) f *= 1.0 - 0.2 * wgt;
    if (ACETAC(p) && !bot_near_cover(c->m, v->pos, 60.0)) f *= 0.92;
    return f;
}

static int ally_near(const bot_ctx *c, bot_vec3 p, double r);

/* W800: Faktor fuer Gegner i mit weiteren wahrgenommenen Gegnern in der Flaeche der Flaechenwaffe aw (je area_share, hoechstens 3), 1 = keiner */
static double area_grp(const bot_ctx *c, const bot_weapon_caps *aw, double au, int i)
{
    double dv;
    int j, n = 0;
    if (!aw) return 1.0;
    dv = dist2d(c->own->pos, c->w->vt[i].pos);
    if (dv < aw->r_min || dv > aw->r_max) return 1.0;
    for (j = 0; j < BOT_MAX_VT; j++)
        if (j != i && bot_enemy(c, j) && (c->s->known & (1u << j)) && dist2d(c->w->vt[j].pos, c->w->vt[i].pos) < aw->area_reach) n++;
    return n > 0 ? 1.0 / (1.0 + au * aw->area_share * (double)(n > 3 ? 3 : n)) : 1.0;
}

static void select_target(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    int i, best = -1, best_raw = -1, best_nogrp = -1;
    double bs = 1e18, cur = 1e18, bs_raw = 1e18, bs_nogrp = 1e18;
    /* W800: Flaechenwaffe an Bord (Wirkradius aus dem Waffensatz, Munition) - weitere Gegner in der Flaeche um ein Ziel nehmen je area_share
     * Schaden mit (FUN_000CF8F0: jeder Gegner-VT darunter); nur wahrgenommene Gegner (known), je Stufe dosiert. Ohne bot_slot_ready: das prueft
     * die Lage zum JETZIGEN Ziel (Lock-Wartezeit, Lohnt-sich) - damit kippte die Wahl, sobald die Wartezeit auf das Gruppenziel ablief */
    const bot_weapon_caps *aw = NULL;
    double au = bot_area_use(p), vmax = 0.0, bs_val = 1e18;
    int best_val = -1;
    if (au > 0.0) {
        int k;
        for (k = 0; k < BOT_WSLOTS; k++) {
            const bot_wslot *sl = &c->own->slot[k];
            const bot_weapon_caps *wk;
            if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || bot_slot_rounds(sl, c->m) <= 0) continue;
            wk = &c->m->wcaps[sl->weapon];
            if (!wk->usable || wk->burst_r <= 0.0) continue;
            if (!aw || wk->area_share * wk->dps > aw->area_share * aw->dps) aw = wk;
        }
    }
    /* W804: bester Wert im Bild (Bezug des Wert-Faktors; die Flaeche bleibt der eigene Faktor von W800) */
    if (c->thr.valid)
        for (i = 0; i < BOT_MAX_VT; i++)
            if (((c->thr.perc >> i) & 1u) && bot_enemy(c, i) && c->thr.val[i] > vmax) vmax = c->thr.val[i];
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v = &c->w->vt[i];
        double sc, grp = 1.0;
        if (!bot_enemy(c, i) || !(s->known & (1u << i))) continue;
        sc = dist2d(c->own->pos, v->pos);
        /* Bedroher ~60 % seiner Distanz. W804: mit Bedrohungsbild zaehlt statt der rohen Lock-Maske nur der wahrgenommene Locker (Warnton der Stufe,
         * einem Gegner im Blick zugeordnet - bot_thr.lock) bzw. der letzte Angreifer (Treffer, wie bot_sense). Der Wert-Faktor kommt dazu; ihn allein
         * zu nehmen (Lock nur x 1,2 im Wert, ueber der Totzone, geteilt durch die Zeit bis zum Abschuss) liess den Locker im Turnier seltener Ziel
         * werden als vorher (Veteran 87 -> 77 %, Ass 84 -> 75 %, Godlike rundum 91 -> 84 %). Der Vorzug fuer jeden, dessen Arm auf mich zeigt
         * (bot_thr.on_me), war breiter als die alte Regel und verlor in der Ersatzwelt (S69 Trupp 19:35 statt 25:27) */
        if (c->thr.valid ? (((c->thr.lock >> i) & 1u) ||((c->w->valid & BOT_W_OWN_ATTACKER) && c->own->last_attacker == i))
                         : (((c->w->valid & BOT_W_OWN_LOCKED_BY) && (c->own->locked_by >> i) & 1) ||
                            ((c->w->valid & BOT_W_OWN_ATTACKER) && c->own->last_attacker == i)))
            sc *= 1.0 - 0.4 * p->w_target;
        if (p->model == 0 && (c->w->valid & BOT_W_VT_HP) && v->hp_max > 0.0 && v->hp < 0.35 * v->hp_max) sc *= 1.0 - 0.25 * p->w_target;
        sc *= bot_ctc_target_f(c, i); /* W890: Traeger meines Containers (vorher 'traegt' nie gesetzt) */
        /* W663: Gegner, den das Spiel schon als Lock-Kandidaten im Fadenkreuz hat, bevorzugen (sofort aufschaltbar) */
        if ((p->feat & BOT_F_LOCKFIRE) && (c->w->valid & BOT_W_OWN_LOCKCAND) && c->own->lock_cand == i) sc *= 0.7;
        else if ((p->feat & BOT_F_LOCKFIRE) && !(c->w->valid & BOT_W_OWN_LOCKCAND) && (c->w->valid & BOT_W_OWN_AIM) && /* W668: Schaetzung */
                 fabs(bot_wrap(bearing(c->own->pos, v->pos) - c->own->aim_yaw)) < bot_lock_cone(&c->m->vcaps[v->type], dist2d(c->own->pos, v->pos)))
            sc *= 0.7;
        /* W685: sichtbare Ziele klar vor nur gemeldeten (Lauf VV0: Seite 1 hielt 22 % der Lebenszeit "sicht" - naechstes Ziel
         * hinter dem Huegel statt eines sichtbaren etwas weiter weg) */
        if (!((s->seen >> i) & 1)) sc *= 2.0;
        /* W685 Stufenmerkmal Ass: Feuer buendeln - Gegner, auf den Verbuendete sichtbar zielen (Arm auf ihn, nahe genug fuer
         * ein Gefecht), bevorzugen; nur beobachtbare Lage (Arm der Verbuendeten), kein Austausch von KI-Zustand */
        if (ACETAC(p) && (c->w->valid & BOT_W_VT_AIM)) {
            int j, n = 0;
            for (j = 0; j < BOT_MAX_VT && n < 2; j++) {
                const bot_vt *a = &c->w->vt[j];
                double da;
                if (j == s->platz || !bot_ally(c, j)) continue;
                da = dist2d(a->pos, v->pos);
                if (da < 700.0 && fabs(bot_wrap(bearing(a->pos, v->pos) - a->aim_yaw)) < 0.06 + 4.0 / bmax(da, 10.0)) n++;
            }
            if (n >= 1) sc *= n >= 2 ? 0.55 : 0.75;
        }
        /* W691 Teamtaktik: Fokusziel des Teams und Gegner, die einen angeschlagenen Verbuendeten bedraengen (Rueckzug decken), bevorzugen;
         * Artillerie nimmt gebundene Ziele (stehen im Gefecht) */
        if (c->team.valid) {
            /* Fokus nur, wenn ich ihn bald wirksam treffe (Ersatzwelt S47, 80 Gefechte: Fokus x 0,7 ueberall 38:28 Siege, nur in ~Wirkreichweite
             * x 0,85 53:23 - ein ferner Fokus zog Bots vom naechsten Bedroher weg; das Buendeln auf sichtbar beschossene Ziele macht ACETAC) */
            /* W723: mit Stellungsguete haelt der Bot den Fokus staerker (Godlike x 0,7 statt x 0,85). Ein Gefahr-Faktor (Schaden je s je LP des
             * Typs) im Fokusziel selbst brach das Kreuzfeuer (S47 Teamtaktik 42:64) und entfiel */
            if (i == c->team.focus && dist2d(c->own->pos, v->pos) < 1.3 * bmax(c->me->prior_reff, 250.0))
                sc *= 1.0 - (0.15 + ((p->feat & BOT_F_FOCUS) ? 0.15 * p->w_pos : 0.0)) * c->team.w;
            if (i == c->team.protect) sc *= 1.0 - 0.3 * c->team.w;
            /* W800: kein Abschlag mehr fuer Ziele nahe an Verbuendeten (vorher x 3 innerhalb 80 m, "Eigenbeschuss") - Friendly Fire ist
             * standardmaessig aus und in der Kampagne immer aus (Nutzer 8.12.), die Artillerie soll dadurch nicht vorsichtiger spielen */
            if (s->team_role == BOT_ROLE_ARTY && c->team.engaged[i]) sc *= 1.0 - 0.3 * c->team.w;
        }
        grp = area_grp(c, aw, au, i);
        if (i == s->target) sc *= 0.75;
        if (sc < bs_nogrp) { bs_nogrp = sc; best_nogrp = i; }
        sc *= grp;
        if (sc < bs_raw) { bs_raw = sc; best_raw = i; }
        sc *= weakness(c, i); /* W690 */
        if (sc < bs_val) { bs_val = sc; best_val = i; }
        sc *= bot_threat_pick(c, i, vmax); /* W804: Wert (Bedrohung, Hilfe, Abschluss) */
        if (i == s->target) cur = sc;
        if (sc < bs) { bs = sc; best = i; }
    }
    if (best != best_raw && best == best_val && best != s->target) s->ctr.weak_pick++;
    if (best != best_val && best != s->target) s->ctr.sit_pick++; /* W804 */
    if (best == best_raw && best != best_nogrp && best != s->target) s->ctr.ar_pick++; /* W800 */
    if (best != s->target) {
        if (s->target >= 0 && cur < 1e17 && c->tick - s->target_since < 40) return; /* Ziel ~2 s halten */
        s->target = best;
        s->target_since = (int)c->tick;
        if (best >= 0 && c->team.valid && best == c->team.focus) s->ctr.team_pick++;
        if (best >= 0 && c->team.valid && best == c->team.protect) s->ctr.protect_pick++;
        if (best >= 0)
            s->react_until = (int)c->tick + (int)(p->reaction_s * 20.0 * (1.0 + 0.3 * p->jitter * bot_rand01(s->seed, c->tick, s->platz, BR_REACT)));
    }
}

/* beste nutzbare Waffe je Eigenschaft */
static int has_weapon(const bot_ctx *c, int want_indirect, int want_scope, double *rmin, double *rmax, double *reff)
{
    int k, found = -1;
    double best = -1.0;
    for (k = 0; k < BOT_WSLOTS; k++) {
        const bot_wslot *sl = &c->own->slot[k];
        const bot_weapon_caps *wc;
        if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || bot_slot_rounds(sl, c->m) <= 0) continue;
        wc = &c->m->wcaps[sl->weapon];
        if (!wc->usable || !bot_slot_ready(c, k)) continue; /* W717: nur Waffen, die in dieser Lage schiessen koennen */
        if (want_indirect && !wc->indirect) continue;
        if (want_scope && !wc->needs_scope) continue;
        if (!want_indirect && !want_scope && (wc->indirect || wc->needs_scope)) continue;
        if (wc->dps * wc->r_eff > best) {
            best = wc->dps * wc->r_eff;
            found = k;
            if (rmin) *rmin = wc->r_min;
            if (rmax) *rmax = wc->r_max;
            if (reff) *reff = wc->r_eff;
        }
    }
    return found;
}

static int ally_near(const bot_ctx *c, bot_vec3 p, double r)
{
    int i;
    for (i = 0; i < BOT_MAX_VT; i++)
        if (bot_ally(c, i) && dist2d(c->w->vt[i].pos, p) < r) return 1;
    return 0;
}

/* W685: Verbuendeter zwischen p und dem Ziel nahe der Linie (wie bot_friend_in_line, von einer Kandidatenstellung aus) */
static int ally_in_line(const bot_ctx *c, bot_vec3 p, bot_vec3 t)
{
    int i;
    double tx = t.x - p.x, tz = t.z - p.z, td = bot_hypot2(tx, tz), ux, uz;
    if (td < 1.0) return 0;
    ux = tx / td;
    uz = tz / td;
    for (i = 0; i < BOT_MAX_VT; i++) {
        double dx, dz, along;
        if (!bot_ally(c, i)) continue;
        dx = c->w->vt[i].pos.x - p.x;
        dz = c->w->vt[i].pos.z - p.z;
        along = dx * ux + dz * uz;
        if (along > 1.0 && along < td - 5.0 && fabs(dx * uz - dz * ux) < 8.0 + 0.03 * along) return 1;
    }
    return 0;
}

static int point_ok(const bot_ctx *c, bot_vec3 p)
{
    if (!bot_nav_passable(c->m, c->me->mclass, p.x, p.z)) return 0;
    if (bot_building_hit(c->m, p.x, p.z, c->me->radius + 4.0)) return 0;
    return 1;
}

static bot_vec3 polar(bot_vec3 o, double yaw, double d)
{
    bot_vec3 p;
    p.x = o.x + bot_sin(yaw) * d;
    p.z = o.z + bot_cos(yaw) * d;
    p.y = o.y;
    return p;
}

/* W719: groesste Reichweite der feuerbereiten Direktwaffen mit Munition (Anfahrt bis dahin auf der eigenen Seite) */
static double ready_rmax(const bot_wslot *rs, const bot_map *m)
{
    double r = 0.0;
    int k;
    for (k = 0; k < BOT_WSLOTS; k++) {
        const bot_weapon_caps *wk;
        if (rs[k].weapon == BOT_NONE || rs[k].weapon >= m->n_weapons || bot_slot_rounds(&rs[k], m) <= 0) continue;
        wk = &m->wcaps[rs[k].weapon];
        if (wk->usable && !wk->indirect && wk->r_max > r) r = wk->r_max;
    }
    return r > 0.0 ? r : 400.0;
}

/* W723: bekannte Gegner (Team-Sicht), die den Punkt q (Boden) in ihrer Reichweite sehen (ihr Augenknoten, mein Zielknoten); skip = nicht zaehlen */
static int seen_by(const bot_ctx *c, bot_vec3 q, int skip)
{
    int k, n = 0;
    for (k = 0; k < BOT_MAX_VT; k++) {
        const bot_vt *vk = &c->w->vt[k];
        const bot_vt_caps *kc;
        if (k == skip || !bot_enemy(c, k) || !(c->s->known & (1u << k))) continue;
        kc = &c->m->vcaps[vk->type];
        if (dist2d(vk->pos, q) < 1.05 * kc->prior_rmax && bot_los(c->m, vk->pos, kc->eye_h, q, c->me->aim_h)) n++;
    }
    return n;
}

/* W723: schlechte Lage ausser dem LP-Rueckzug (unter Beschuss): Ueberzahl - n_seen Gegner sehen mich in ihrer Reichweite, mindestens zwei mehr
 * als wir in 350 m (mit mir), und meine LP unter der Haelfte (gesund in Ueberzahl zurueck kostete in der Ersatzwelt Gefechte: Godlike mit
 * gegen ohne 227:253 von 480) -, oder Munition: feuerbereite Direktwaffen zusammen unter 10 % ihres Vollbestands. 0 = nein, 1 = Ueberzahl,
 * 2 = Munition. */
static int bad_spot(const bot_ctx *c, int n_seen)
{
    double have = 0.0, full = 0.0;
    int k, n_al = 1;
    for (k = 0; k < BOT_MAX_VT; k++)
        if (bot_ally(c, k) && dist2d(c->w->vt[k].pos, c->own->pos) < 350.0) n_al++;
    if (n_seen >= n_al + 2 && hp_frac(c) < 0.5) return 1;
    for (k = 0; k < BOT_WSLOTS; k++) {
        const bot_wslot *sl = &c->own->slot[k];
        const bot_weapon_caps *wk;
        if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons) continue;
        wk = &c->m->wcaps[sl->weapon];
        if (!wk->usable || wk->indirect || wk->ammo_total <= 0.0) continue;
        have += bot_slot_rounds(sl, c->m);
        full += wk->ammo_total;
    }
    return full > 0.0 && have < 0.1 * full ? 2 : 0;
}

/* Positionsbewertung nach dem Gefechtsmodell -> Bewegungsziel, ATTACK oder FLANK */
static void eval_positions(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    const at_prior *ap = &AT_PRIOR[c->me->archetype];
    double reff = 300.0, rmax = 400.0, rmin = 0.0, er, bands[BOT_RANGE_BANDS], best = -1e18, best_alpha = 0.0, hpf = hp_frac(c);
    double fear = (1.0 - hpf) * 2.0 * ap->fear, wflank = bclamp(p->w_flank * ap->flank * 1.2, 0.0, 1.0);
    double tv = bot_hypot2(c->tvel.x, c->tvel.z), my_hp = bmax(c->me->hp * hpf, 1.0); /* eigene LP ueber den Typ (Anteil aus dem Weltbild) */
    double phi_me = bot_wrap(bearing(c->tpos, c->own->pos) - c->tyaw);
    double wpos = (p->feat & BOT_F_POSLOS) ? p->w_pos : 0.0, rw;
    int nb = 0, b, a, nang = p->model >= 1 ? 12 : 1, e = s->target, far, pair, hid2, best_hid2 = 0, keep;
    int best_cell = -1, had, hold_ok = 0, icpt = 0; /* W809: Rasterzelle der Wahl; bisheriges Stellungsziel stammt aus der letzten Stellungswahl; gueltig
                                                      * bewertet; Stellungen um den Abfangpunkt */
    double los2, grid0, gref, rready, hold_sc = 0.0, hy;
    double h_raw = 0.0, h_bf = 1.0, h_in = 0.0, h_in2 = 0.0, b_raw = 0.0, b_bf = 1.0, b_in = 0.0, b_in2 = 0.0; /* W809 Messung: Terme am gehaltenen/gewaehlten Punkt */
    int h_los = 1, b_los = 1;
    bot_vec3 bestp = c->own->pos, tc = c->tpos, cg, hp;
    bot_wslot rs[BOT_WSLOTS]; /* W717: feuerbereite Waffen */
    bot_ready_slots(c, rs);
    has_weapon(c, 0, 0, &rmin, &rmax, &reff);
    if (reff < 60.0) reff = bmax(60.0, rmax * 0.6);
    /* W691 Flanke zu zweit: bindet ein Verbuendeter das Ziel von vorn (Deckungsfeuer), lohnt die Flanke mehr (ob sie allein gelingt, sagt
     * schon der Totwinkel-Faktor: Kreisbahn schneller als die Drehrate des Ziels) */
    if (c->team.valid && c->team.binder[e] >= 0 && c->team.binder[e] != s->platz)
        wflank = bclamp(wflank * (1.0 + 0.6 * c->team.w), 0.0, 1.0);
    /* W696 Abfangen statt Hinterherfahren: fern vom Ziel (> 2,5 x r_eff) die Stellungen um den Punkt legen, an dem das fahrende Ziel
     * bei meiner Ankunft etwa sein wird (beobachtete Geschwindigkeit, 60 %, hoechstens 12 s voraus) */
    /* W809: had = das bisherige Stellungsziel stammt aus der Stellungswahl des letzten Takts gegen dasselbe Ziel; mit Stellung halten haben die Umschalter
     * Abfangen und Anfahrt eine Hysterese (bot_pos_hyst: wer schon abfaengt bzw. anfaehrt, hoert erst unter der um BOT_HOLD_HYST x w_hold kleineren Schwelle auf) */
    had = s->ep_t > 0 && c->tick - s->ep_t <= 2 * TACTIC_TICKS && s->ep_tgt == e && (s->intent == BOT_INT_ATTACK || s->intent == BOT_INT_FLANK);
    hy = bot_pos_hyst(c, had && s->ep_icpt);
    if (c->tdist > 2.5 * reff * hy && tv > 3.0 * hy) {
        double tl = bclamp((c->tdist - reff) / bmax(0.6 * c->me->v_max, 5.0), 0.0, 12.0) * 0.6;
        bot_vec3 q = c->tpos;
        q.x += c->tvel.x * tl;
        q.z += c->tvel.z * tl;
        if (bot_nav_passable(c->m, c->me->mclass, q.x, q.z)) { tc = q; icpt = 1; }
    }
    er = c->tcaps->prior_reff;
    if (s->obs_weapon[e] != BOT_NONE && s->obs_weapon[e] < c->m->n_weapons) er = c->m->wcaps[s->obs_weapon[e]].r_eff;
    /* W717: Rekrut (eine Stellung auf seiner Seite) haelt einen Abstand, auf dem er schon wirkt, statt auf 0,8 r_eff zurueckzuweichen - mit
     * Lenkrakete (r_eff ~ 0,8 r_max) fuhr er mit dem Ruecken zum Ziel weg und kam nie zum Lock (S52) */
    if (p->model == 0) { bands[nb++] = c->tdist < 0.8 * reff ? bmax(c->tdist, rmin + 30.0) : 0.8 * reff; }
    else {
        bands[nb++] = bmax(0.35 * reff, rmin + 30.0);
        bands[nb++] = 0.6 * reff;
        bands[nb++] = 0.85 * reff;
        bands[nb++] = 1.0 * reff;
        if (er * 1.15 < rmax * 0.95 && er * 1.15 > 0.5 * reff) bands[nb++] = er * 1.15; /* Kiting-Band */
    }
    /* W810 Kampfentfernung nach Waffe: Wunschentfernung aus eigener und wahrgenommener Gegnerwaffe als weiteres Band (bot_range.c) */
    rw = bot_range_use(p);
    if (rw > 0.0) nb = bot_range_bands(c, bot_range_want(c, rs, p->w_aggression * ap->aggr, BOT_ENGAGE_FEAR0 + fear, my_hp), rw, rmin, bands, nb);
    /* W719 Anfahrt: weiter als 1,3 x Reichweite der bereiten Direktwaffen erst auf meiner Seite auf Kampfdistanz (Stellungen +-0,5 rad um die
     * eigene Richtung vom Ziel aus), Flanke/Ruecken erst in Reichweite - vorher lag das Stellungsziel oft hinter dem Ziel und der Weg dorthin
     * fuehrte ausserhalb der Reichweite um das Ziel herum (Turnier W719-Basis: 30-55 % der Lebenszeit "reichweite", davon viel in Absicht
     * Flanke bzw. Band 1-3 x Reichweite). Bindet ein Partner das Ziel, bleibt die volle Wahl (Flanke zu zweit). */
    pair = c->team.valid && c->team.binder[e] >= 0 && c->team.binder[e] != s->platz; /* ein Partner bindet das Ziel (Kreuzfeuer) */
    rready = ready_rmax(rs, c->m);
    far = p->model >= 1 && !pair && c->tdist > 1.3 * rready * bot_pos_hyst(c, had && s->ep_far);
    /* W723: Sichtlinien der weiteren Gegner nur, wenn ich das Ziel allein bekaempfe - bindet ein Partner es, hat die Kreuzfeuer-Stellung
     * (bot_team_cross/bot_team_sep) Vorrang: mit Sichtlinien auch im Verbund zerfiel das Kreuzfeuer (Ersatzwelt S47 Teamtaktik an gegen aus
     * 43-50:53-60 statt 74:28, Kreuzfeuer 16/16 %); allein gewinnt die Seite mit Sichtlinien (S47 64:46 mit dieser Regel) */
    if (pair) wpos = 0.0;
    wflank = bclamp(wflank * bot_pos_flank_mul(c, e, pair), 0.0, 1.0); /* W807: Flanke nur gegen ein gebundenes Ziel */
    los2 = bot_pos_los2_w(c, pair); /* W807: Sichtlinie zum zweiten Bedroher */
    grid0 = bot_pos_grid0(c, phi_me); /* W807: Raster der Stellungen an meiner Peilung statt an der Rumpfgier des Ziels (0 = wie bisher) */
    if (far) nang = 5;
    /* W809 Messung: Bezugsrichtung des Rasters (Anfahrt bzw. B4: meine Peilung vom Ziel; sonst die Rumpfgier des Ziels) */
    gref = (far || grid0 != 0.0) ? bearing(tc, c->own->pos) : c->tyaw;
    /* W809 Stellung halten (BOT_F_POSKEEP, Profil w_hold, bot_position.c): das bisherige Stellungsziel ist ein eigener Kandidat (Band nb) mit Wechselschwelle.
     * Ohne den Baustein wird es nur fuer die Messung bewertet (pq_hm, W813: nur im Labor, s->measure) und nimmt an der Wahl nicht teil. */
    hp = s->goal; /* W809: bisherige Stellung relativ zum Ziel (gleiche Weltrichtung und Abstand vom Mittelpunkt) - faehrt das Ziel, faehrt sie mit */
    if (had) {
        hp.x += tc.x - s->ep_tcx;
        hp.z += tc.z - s->ep_tcz;
    }
    keep = bot_pos_keep_ok(c, tc, hp, bands, nb, rready, had);
    for (b = 0; b < nb + (keep || (had && s->measure)); b++) {
        double d = b < nb ? bmax(bands[b], 50.0) : bmax(dist2d(tc, hp), 50.0);
        for (a = 0; a < (b < nb ? nang : 1); a++) {
            double phi = b == nb ? bot_wrap(bearing(tc, hp) - c->tyaw)
                                 : far ? bot_wrap(phi_me + (a - 2) * 0.25) : p->model >= 1 ? (grid0 != 0.0 ? bot_wrap(grid0 + a * (BOT_PI / 6.0) - BOT_PI) : (a * (BOT_PI / 6.0)) - BOT_PI) : phi_me;
            double alpha = fabs(bot_wrap(phi)), omega, vc_t, vc_me, out, in, bf, sc, travel, in1, raw;
            int los_ok = 1;
            bot_vec3 cand = b == nb ? hp : polar(tc, c->tyaw + phi, d);
            if (!point_ok(c, cand)) continue;
            omega = c->me->v_max * 0.75 / d;
            vc_t = tv * 0.7;
            vc_me = (alpha > c->tcaps->arm_range) ? c->me->v_max * 0.75 : c->me->v_max * 0.3;
            out = bot_dmg_rate_u(c->m, c->me, rs, BOT_WSLOTS, c->tcaps, d, vc_t + 0.3 * vc_me,
                                 p->lead, 1, bot_area_use(p)) / bmax(c->t_hp_est, 1.0);
            out = bot_range_out(c, rs, d, vc_t + 0.3 * vc_me, out, rw); /* W810: eigene Wirkung mit Lock-Zielfehler und Chaff (Anteil w_range) */
            /* W668: ohne Sichtlinie zum Ziel kein Schuss von dort (Lauf B0M2: haeufigster Haltegrund "sicht", 32343 Ticks) */
            cg = cand;
            if (c->m->valid & BOT_M_HEIGHT) cg.y = bot_ground(c->m, cand.x, cand.z);
            if (p->model >= 1) {
                if (!bot_los(c->m, cg, c->me->eye_h, tc, c->tcaps->aim_h)) { out *= 0.25; los_ok = 0; } /* W719: Augen-/Zielknoten je Typ */
                /* W685: Verbuendeter in der Schusslinie von dort (Lauf AV1: Kolonne hinter dem Vordermann, "freund" bis 17 %) */
                else if (ally_in_line(c, cand, tc)) out *= 0.4;
            }
            bf = bot_blind_factor(c->tcaps, alpha, omega, fabs(phi_me));
            bf = 1.0 - wflank * (1.0 - bf);
            in = enemy_dmg(c, e, d, vc_me) * bf / my_hp;
            in *= bot_team_cross(c, e, cand); /* W691 Kreuzfeuer: aus anderer Richtung als der Verbuendete, den das Ziel bekaempft */
            in1 = in;
            /* W685 Stufenmerkmal Ass: Lagebild - auch andere bekannte Gegner in Reichweite der Stellung zaehlen (nicht ins
             * Kreuzfeuer fahren, Ueberzahl meiden), 0,6 x. W723: mit Stellungsguete (allein am Ziel) zaehlt, wer die Stellung auch sieht (sein
             * Auge, mein Zielknoten) - ein Gebaeude oder Hang zwischen mir und dem zweiten Gegner nimmt ihn aus dem Austausch (Godlike 0,12 x statt
             * 0,6 x) */
            hid2 = 0;
            if (ACETAC(p) || los2 > 0.0) {
                int k;
                for (k = 0; k < BOT_MAX_VT; k++) {
                    const bot_vt *vk = &c->w->vt[k];
                    const bot_vt_caps *kc = &c->m->vcaps[vk->type];
                    double dk, fk = 0.6;
                    if (k == e || !bot_enemy(c, k) || !(s->known & (1u << k))) continue;
                    dk = dist2d(vk->pos, cand);
                    if (dk >= kc->prior_rmax) continue;
                    if (los2 > 0.0) fk = bot_pos_other(c, k, cg, los2, &hid2); /* W807: Anteil aus dem Bedrohungsbild, Sichtlinie */
                    else if (wpos > 0.0 && !bot_los(c->m, vk->pos, kc->eye_h, cg, c->me->aim_h)) { fk *= 1.0 - 0.8 * wpos; hid2++; }
                    in += fk * enemy_dmg(c, k, dk, vc_me) / my_hp;
                }
            }
            travel = dist2d(c->own->pos, cand) / bmax(c->me->v_max, 1.0);
            /* W696: erlittener Schaden zaehlt bei vollen LP nur BOT_ENGAGE_FEAR0-fach (vorher 1 + Angst): mit Gewicht 1 war bei
             * gleich starken Gegnern jede Stellung in Reichweite negativ (0,95 x out - 1 x in), jede ausser Reichweite nur -0,01 - die
             * Bots mieden faire Gefechte und hielten sich bei 1,5-3 x Reichweite auf (Lauf B0av: Kontakt 10-18 %, Ass mit Lagebild am
             * passivsten). Wie ein Spieler: gesund kaempfen, mit sinkenden LP (Angst) auf Abstand gehen. */
            sc = p->w_aggression * ap->aggr * out - (BOT_ENGAGE_FEAR0 + fear) * in;
            /* W685: Reiseweg kostet immer - vorher wurde auch ein negativer Wert durch (1 + Weg) geteilt, d. h. bei unguenstigem
             * Austausch (Spaeher/Leichte gegen Schwere) gewann die fernste Stellung (Lauf AV2: halbe Lebenszeit ausser Reichweite) */
            sc = sc >= 0.0 ? sc / (1.0 + travel / 25.0) : sc * (1.0 + travel / 25.0);
            if (out <= 0.0) sc -= 0.01; /* ohne Wirkung kein Wert */
            if (ally_near(c, cand, 45.0)) sc -= fabs(sc) * 0.3 + 0.002;
            if (c->team.valid) { /* W691: aus anderer Richtung als der bindende Verbuendete (Kreuzfeuer), nicht in seiner Linie */
                double sep = bot_team_sep(c, e, cand);
                if (sep < 0.35) sc -= fabs(sc) * 0.15 * c->team.w;
                else if (sep >= 0.8 && sep <= 2.4) sc += fabs(sc) * 0.2 * c->team.w;
            }
            raw = sc;
            if (b == nb) { h_raw = sc; h_bf = bf; h_in = in; h_in2 = in - in1; h_los = los_ok; } /* W809 Messung */
            if (dist2d(cand, s->goal) < 50.0) sc += fabs(sc) * 0.08; /* Hysterese */
            if (b == nb) { /* W809: bisherige Stellung - Wert fuer die Messung, mit dem Baustein Wechselschwelle */
                hold_sc = sc;
                hold_ok = 1;
                if (!keep) continue;
            }
            if (b == nb) sc += bot_pos_keep_bonus(c, sc, best); /* W809: Wechselschwelle */
            if (p->model == 0 || sc > best) {
                best = sc;
                bestp = cand;
                best_alpha = alpha;
                best_hid2 = hid2;
                best_cell = b < nb ? b * nang + a : -2;
                b_raw = raw; b_bf = bf; b_in = in; b_in2 = in - in1; b_los = los_ok; /* W809 Messung (Raster: Wert ohne Abzuege nach der Hysterese genuegt) */
            }
        }
    }
    if (best <= -1e17) { /* nichts erreichbar: direkt annaehern */
        bestp = polar(tc, bearing(tc, c->own->pos), 0.8 * reff);
        best_alpha = fabs(phi_me);
    }
    s->eng_dist = dist2d(bestp, tc);
    { /* W809 Messung (nur Zaehler/Messzustand): Mechanismus eines Stellungswechsels > 60 m (Index in pq_sc + 1) und Abstand der bisherigen Stellung zum
       * besten Kandidaten (pq_hm), ausgewertet in bot_pos_count (nur bei gleichem Ziel und gleicher Absicht) */
        int cause = 0, hm = 4, lat = 0, hd = 5;
        if (had && dist2d(bestp, s->goal) > 60.0) {
            lat = fabs(bot_wrap(bearing(tc, bestp) - bearing(tc, s->goal))) > 0.35;
            if (far != s->ep_far) cause = 3;
            else if (fabs(bands[0] - s->ep_band0) > 1.0) cause = 4;
            else if (nb != s->ep_nb) cause = 5;
            else if (best_cell == s->ep_cell && best_cell >= 0)
                cause = s->eng_dist * fabs(bot_wrap(gref - s->ep_tyaw)) >= bot_hypot2(tc.x - s->ep_tcx, tc.z - s->ep_tcz) ? 1 : 2;
            else cause = 6;
            if (hold_ok) {
                double mg = (best - hold_sc) / bmax(fabs(best), 1e-12), ref = bmax(fabs(s->ep_raw), 1e-12);
                hm = mg < 0.05 ? 0 : mg < 0.2 ? 1 : mg < 0.5 ? 2 : 3;
                /* welcher Term am gehaltenen Punkt kippte gegenueber der Wahl im letzten Takt */
                if ((s->ep_raw - h_raw) / ref < 0.05) hd = 0;
                else if (s->ep_los && !h_los) hd = 1;
                else if (fabs(h_bf - s->ep_bf) > 0.15) hd = 2;
                else if (fabs(h_in2 - s->ep_in2) > 0.25 * bmax(s->ep_in, 1e-12)) hd = 3;
                else hd = 4;
            }
        }
        if (!had || dist2d(bestp, s->goal) > BOT_HOLD_R) s->ep_g0 = (int)c->tick; /* W809: neue Stellung - Haltezeit beginnt */
        s->ep_cause = cause;
        s->ep_hm = hm;
        s->ep_lat = lat;
        s->ep_hd = hd;
        s->ep_raw = b_raw;
        s->ep_bf = b_bf;
        s->ep_in = b_in;
        s->ep_in2 = b_in2;
        s->ep_los = b_los;
        s->ep_t = (int)c->tick;
        s->ep_tgt = e;
        s->ep_cell = best_cell;
        s->ep_far = far;
        s->ep_icpt = icpt;
        s->ep_nb = nb;
        s->ep_band0 = bands[0];
        s->ep_tyaw = gref;
        s->ep_tcx = tc.x;
        s->ep_tcz = tc.z;
    }
    if (best_hid2) s->ctr.pos_hid++; /* W723: gewaehlte Stellung vor einem weiteren Gegner verdeckt */
    s->ctr.flanks += (s->intent != BOT_INT_FLANK && best_alpha > c->tcaps->arm_range && fabs(phi_me) < c->tcaps->arm_range) ? 1u : 0u;
    if (s->intent != BOT_INT_FLANK && best_alpha > c->tcaps->arm_range && fabs(phi_me) < c->tcaps->arm_range && c->team.valid &&
        c->team.binder[e] >= 0 && c->team.binder[e] != s->platz)
        s->ctr.pair_flank++; /* W691: Flanke mit bindendem Partner */
    /* W685: fern vom Ziel (> 2 x Reichweite) erst direkt heran, Flanke/Kreisbahn erst in der Naehe (Lauf AV3: "reichweite" fast
     * nur in der Absicht Flanke bei > 3 x Reichweite) */
    /* W719: allein Flanke/Kreisbahn erst in Reichweite (1,2 x r_max): der Eintritt in die Kreisbahn faehrt ab 1,8 x Kreisradius um das Ziel
     * herum - ausserhalb der Reichweite ohne Schuss. Bindet ein Partner das Ziel, lohnt der weite Weg in den Ruecken (Flanke zu zweit, W691) -
     * dann wie bisher bis 2 x r_max. */
    if (best_alpha > c->tcaps->arm_range - 0.1 && fabs(phi_me) < c->tcaps->arm_range - 0.1 && p->model >= 1 &&
        c->tdist <= (pair ? 2.0 : 1.2) * rmax) {
        s->intent = BOT_INT_FLANK;
        /* Feuer halten (Ueberraschung) nur mit echtem Tempovorteil und solange das Ziel nicht auf uns schiesst */
        /* W691: bindet ein Verbuendeter das Ziel schon, ist die Ueberraschung vorbei - mitschiessen (Kreuzfeuer) statt Feuer halten */
        s->flank_hold = (wflank > 0.3 && !c->t_firing_at_me && c->t_hp_est > 0.3 * c->tcaps->hp &&
                         c->me->v_max > 1.15 * c->tcaps->v_max && !(c->team.valid && c->team.binder[e] >= 0 && c->team.binder[e] != s->platz));
    } else {
        s->intent = BOT_INT_ATTACK;
        if (s->flank_hold && (fabs(phi_me) >= c->tcaps->arm_range + 0.1 || c->t_firing_at_me)) s->flank_hold = 0;
        if (best_alpha <= c->tcaps->arm_range - 0.1) s->flank_hold = 0;
    }
    s->goal = bestp;
}

/* Deckungspunkt: in der Naehe, vom Ziel aus nicht sichtbar. W723 mit Stellungsguete: alle vier Ringe (50-200 m) pruefen; jeder weitere bekannte
 * Gegner, der den Punkt in seiner Reichweite sieht, kostet wie 150 m Umweg (x w_pos), ein Punkt naeher am Ziel 100 m, Verbuendete in 150 m
 * sparen 40 m - vorher endete der Rueckzug oft hinter dem Ziel-Gebaeude im Blick des zweiten Gegners. Das bisherige Rueckzugsziel zaehlt
 * als weiterer Kandidat mit 60 m Vorteil (x w_pos): die Ringe liegen um die eigene Position, ohne Hysterese sprang das Ziel mit jedem Takt
 * und der Bot kam nie an (S54: 0 von 40 Takten am selben Punkt). */
static int find_cover(bot_ctx *c, bot_vec3 *out)
{
    const bot_map *m = c->m;
    double bestd = 1e18, wpos = (c->s->prof.feat & BOT_F_RETREAT) ? c->s->prof.w_pos : 0.0, dme = dist2d(c->own->pos, c->tpos);
    /* W804: Rueckzug mit Bedrohungsbild - jeder weitere Gegner mit Bedrohung, der den Punkt sieht, kostet wie 150 m Umweg (x w_sit) */
    double wthr = (c->thr.valid && c->s->intent == BOT_INT_RETREAT) ? c->thr.w : 0.0;
    int r, a, found = 0;
    for (r = (wpos > 0.0 && c->s->intent == BOT_INT_RETREAT) ? 0 : 1; r <= 4; r++) {
        /* W804: ohne Abzuege (w_pos 0) ist d >= 50 r - ein weiterer Ring kann nicht mehr gewinnen (spart Sichtlinien, gleiches Ergebnis) */
        if (found && wpos <= 0.0 && 50.0 * r >= bestd) break;
        for (a = 0; a < (r ? 12 : 1); a++) {
            bot_vec3 p = r ? polar(c->own->pos, a * (BOT_PI / 6.0), 50.0 * r) : c->s->goal;
            double d;
            if (!point_ok(c, p)) continue;
            d = dist2d(c->own->pos, p) + 0.3 * bmax(0.0, 300.0 - dist2d(p, c->tpos));
            if (wpos <= 0.0 && d >= bestd) continue; /* W804: Zuschlaege sind >= 0 - kann nicht gewinnen, vor der Sichtlinie (gleiches Ergebnis) */
            p.y = bot_ground(m, p.x, p.z);
            if (bot_los(m, c->tpos, c->tcaps->eye_h, p, c->me->aim_h)) continue; /* W719: sieht mich das Ziel (sein Auge, mein Zielknoten)? */
            if (wpos > 0.0) {
                if (!r) d -= 60.0 * wpos;
                if (d - 40.0 * wpos >= bestd) continue; /* kann nicht mehr gewinnen (spart Sichtlinien) */
                if (r && dist2d(p, c->tpos) < dme - 20.0) d += 100.0 * wpos; /* das gewaehlte Ziel nicht nachtraeglich bestrafen */
                if (ally_near(c, p, 150.0)) d -= 40.0 * wpos;
                if (d < bestd) d += 150.0 * wpos * seen_by(c, p, c->s->target);
            }
            if (wthr > 0.0 && d < bestd) d += 150.0 * wthr * bot_threat_seen_by(c, p, c->s->target);
            if (d < bestd) { bestd = d; *out = p; found = 1; }
        }
        if (found && wpos <= 0.0 && wthr <= 0.0) return 1;
    }
    return found;
}

static void artillery_spot(bot_ctx *c, double rmin, double rmax)
{
    bot_state *s = c->s;
    const bot_map *m = c->m;
    double best = -1e18, base = bearing(c->tpos, c->own->pos), d = bclamp(0.75 * rmax, 1.6 * rmin, rmax * 0.9);
    int a;
    for (a = -3; a <= 3; a++) {
        bot_vec3 p = polar(c->tpos, base + a * 0.3, d);
        double sc;
        if (!point_ok(c, p)) continue;
        p.y = bot_ground(m, p.x, p.z);
        sc = -dist2d(c->own->pos, p) / 400.0;
        /* W730: legt das Spiel das Rohr (vm.aim_rmax), trifft Steilfeuer nur unter Lock - der braucht beim Aufschalten Sicht aufs Ziel */
        if (m->vm.aim_rmax) { if (!bot_los(m, p, c->me->eye_h, c->tpos, c->tcaps->aim_h)) sc -= 2.0; }
        else if (!bot_los(m, c->tpos, c->tcaps->eye_h, p, c->me->aim_h)) sc += 1.0; /* verdeckt */
        if (ally_near(c, p, 45.0)) sc -= 0.5;
        if (sc > best) { best = sc; s->goal = p; }
    }
    if (best <= -1e17) s->goal = polar(c->tpos, base, d);
    s->eng_dist = d;
}

static void sniper_spot(bot_ctx *c, double reff)
{
    bot_state *s = c->s;
    const bot_map *m = c->m;
    double best = -1e18, base = bearing(c->tpos, c->own->pos);
    int a, r;
    for (r = 0; r < 3; r++) {
        double d = reff * (0.55 + 0.15 * r);
        for (a = -4; a <= 4; a++) {
            bot_vec3 p = polar(c->tpos, base + a * 0.25, d);
            double sc;
            if (!point_ok(c, p)) continue;
            p.y = bot_ground(m, p.x, p.z);
            if (!bot_los(m, p, c->me->eye_h, c->tpos, c->tcaps->aim_h)) continue;
            sc = -dist2d(c->own->pos, p) / 300.0 + (bot_near_cover(m, p, 60.0) ? 0.6 : 0.0);
            if (c->tick < s->snipe_reloc_until && dist2d(p, s->snipe_spot) < 150.0) sc -= 3.0; /* Stellung wechseln */
            if (ally_near(c, p, 45.0)) sc -= 0.5;
            if (sc > best) { best = sc; s->goal = p; }
        }
    }
    if (best <= -1e17) s->goal = polar(c->tpos, base, reff * 0.7);
    s->eng_dist = dist2d(s->goal, c->tpos);
}

/* W699 Mittelfeld: Mitte der eigenen bzw. gegnerischen Basen (Besitz am Spielstand, ohne Gegnerbasis deren Startpunkt aus der
 * Karte); 0 = keine Front bestimmbar. Nur Kartenwissen und Basenbesitz (wie ein Spieler auf der Karte), keine Gegnerpositionen. */
static int front_axis(const bot_ctx *c, bot_vec3 *own, bot_vec3 *enemy)
{
    const bot_world *w = c->w;
    const bot_state *s = c->s;
    double ox = 0.0, oz = 0.0, ex = 0.0, ez = 0.0;
    int i, no = 0, ne = 0;
    if (s->side < 0) return 0;
    for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++) {
        if (w->base[i].owner == s->side) { ox += w->base[i].pos.x; oz += w->base[i].pos.z; no++; }
        else if (w->base[i].owner >= 0) { ex += w->base[i].pos.x; ez += w->base[i].pos.z; ne++; }
    }
    for (i = 0; i < c->m->n_goals && (!no || !ne); i++) {
        if (c->m->goal_kind[i] != BOT_GOAL_SPAWN || c->m->goal_side[i] < 0) continue;
        if (!no && c->m->goal_side[i] == s->side) { ox = c->m->goal[i].x; oz = c->m->goal[i].z; no = 1; }
        if (!ne && c->m->goal_side[i] != s->side) { ex = c->m->goal[i].x; ez = c->m->goal[i].z; ne = 1; }
    }
    if (!no) { ox = s->run_x; oz = s->run_z; no = 1; } /* eigener Startplatz dieses Lebens */
    if (!ne) return 0;
    own->x = ox / no; own->z = oz / no; own->y = 0.0;
    enemy->x = ex / ne; enemy->z = ez / ne; enemy->y = 0.0;
    return dist2d(*own, *enemy) > 600.0;
}

/* W699 Vorruecken ins Mittelfeld statt Basenkette (W696: Erstkontakt nach ~130 s, die Haelfte der Bots fuhr zu Seitenbasen ohne
 * Gegner; nach einem Gefecht ging es zur naechsten Basis statt zum Gegner - Kontakt nach dem Erstkontakt oft < 30 %). Die Mitte der
 * Achse eigene -> gegnerische Basen ist fuer beide Seiten gleich weit (dort treffen sich zwei gleich schnelle Seiten zuerst); wer
 * die Mitte erreicht hat (Lage auf der Achse >= 42 %), rueckt auf die Gegnerbasis vor - auf dem Weg, den ausrueckende Gegner nehmen.
 * Mit dem Besitz der Basen wandert die Front. Seitlich nach Platz gestaffelt (+-2 x 110 m), damit die Gruppe eine breitere Front
 * abdeckt. Fremde Basen bis 450 m werden im Vorbeifahren eingenommen (no_target_goal). 1 = Ziel gesetzt. */
static int front_goal(bot_ctx *c)
{
    bot_state *s = c->s;
    bot_vec3 o, e, g;
    double ax, az, len, t, nx, nz, lat;
    int k;
    if (!front_axis(c, &o, &e)) return 0;
    ax = e.x - o.x;
    az = e.z - o.z;
    len = bot_hypot2(ax, az);
    ax /= len;
    az /= len;
    t = ((c->own->pos.x - o.x) * ax + (c->own->pos.z - o.z) * az) / len;
    nx = az;
    nz = -ax;
    lat = 110.0 * (double)((s->platz % 5) - 2);
    if (t < 0.42) { g.x = o.x + ax * 0.5 * len + nx * lat; g.z = o.z + az * 0.5 * len + nz * lat; }
    else { g.x = e.x + nx * lat; g.z = e.z + nz * lat; }
    s->leash = t < 0.85 ? bot_team_leash(c, o.x, o.z, ax, az) : 1.0; /* W691: geschlossen vorruecken */
    g.y = 0.0;
    /* befahrbaren Punkt in der Naehe suchen (Wasser/Fels/Gebaeude), sonst die Mitte selbst */
    for (k = 0; k < 24 && !point_ok(c, g); k++) {
        double r = 60.0 * (1 + k / 8), a = (k % 8) * 0.785398163;
        bot_vec3 q;
        q.x = g.x + bot_sin(a) * r;
        q.z = g.z + bot_cos(a) * r;
        q.y = 0.0;
        if (point_ok(c, q)) { g = q; break; }
    }
    s->intent = BOT_INT_SEARCH;
    s->goal = g;
    s->ctr.front_ticks += TACTIC_TICKS;
    return 1;
}

/* W691: ein Verbuendeter steht naeher an p als d und hoechstens r davon entfernt (er erledigt die Aufgabe schon) */
static int ally_at(const bot_ctx *c, bot_vec3 p, double d, double r)
{
    int j;
    for (j = 0; j < BOT_MAX_VT; j++) {
        double dj;
        if (!bot_ally(c, j)) continue;
        dj = dist2d(c->w->vt[j].pos, p);
        if (dj < d - 1e-6 && dj <= r) return 1;
    }
    return 0;
}

static void no_target_goal(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_world *w = c->w;
    int i, best = -1;
    double bd = 1e18;
    /* W699: kuerzlich (<= 20 s) gesehene Gegner zuerst aufsuchen - auch im Conquest (vorher fuhr der Bot nach dem Verlust der Sicht
     * zur naechsten Basis weiter) */
    for (i = 0; i < BOT_MAX_VT; i++) {
        if (!bot_enemy(c, i) || s->last_seen_tick[i] <= -100000) continue;
        if (c->tick - s->last_seen_tick[i] < 400 && c->tick - s->last_seen_tick[i] < bd) { bd = (double)(c->tick - s->last_seen_tick[i]); best = i; }
    }
    if (best >= 0 && dist2d(c->own->pos, s->last_seen[best]) > 60.0) { s->intent = BOT_INT_SEARCH; s->goal = s->last_seen[best]; return; }
    best = -1;
    bd = 1e18;
    if ((w->valid & BOT_W_MODE) && w->mode == BOT_MODE_CONQUEST && (w->valid & BOT_W_BASES)) {
        /* W699: fremde Basis in der Naehe (<= 450 m, in diesem Leben noch nicht erreicht) im Vorbeifahren einnehmen, sonst Front */
        for (i = 0; i < w->n_bases && i < BOT_MAX_BASES && i < 32; i++) {
            double d = dist2d(c->own->pos, w->base[i].pos);
            if (d < w->base[i].radius * 1.2) s->base_seen |= 1u << i;
            if ((w->base[i].owner == s->side && s->side >= 0) || (s->base_seen >> i & 1u) || d > 450.0) continue;
            /* W691: ein naeherer Verbuendeter steht schon an der Basis (<= 1,5 x Radius) - er nimmt sie, ich fahre weiter. Nur "naeher" reichte
             * nicht: beim gemeinsamen Start ueberliess Platz 7 auf Mission 11 die Basis und fuhr zur Front hinter geschlossenen Tueren (Fahrtest t4:
             * 444 s vor der Wand; W702 fuhr er zur Basis) */
            if (c->team.valid && ally_at(c, w->base[i].pos, d, 1.5 * w->base[i].radius)) continue;
            if (d < bd) { bd = d; best = i; }
        }
        if (best >= 0) { s->intent = BOT_INT_BASE; s->goal = w->base[best].pos; return; }
        best = -1;
        bd = 1e18;
        if (front_goal(c)) return;
    }
    if ((w->valid & BOT_W_MODE) && w->mode == BOT_MODE_CONQUEST && (w->valid & BOT_W_BASES)) {
        /* W662: fremde Basen zuerst (dort ruecken Gegner aus = Kontakt), eigene nur ohne andere; eine erreichte Basis
         * gilt als besucht (weiter zur naechsten), Bots verteilen sich auf die zwei naechsten Kandidaten (kein Pulk).
         * W696: "besucht" bleibt gespeichert (base_seen) - vorher galt es nur innerhalb von 1,2 x Radius: der Bot fuhr zur
         * naechsten Basis, war nach wenigen Metern wieder draussen, kehrte um und blieb am Rand stehen (Mission 5, 11 Basen) */
        double sc[BOT_MAX_BASES];
        int n = 0, ord[BOT_MAX_BASES], j, k, open_n = 0;
        for (i = 0; i < w->n_bases && i < BOT_MAX_BASES && i < 32; i++)
            if (dist2d(c->own->pos, w->base[i].pos) < w->base[i].radius * 1.2) s->base_seen |= 1u << i;
        for (i = 0; i < w->n_bases && i < BOT_MAX_BASES && i < 32; i++)
            if (!(w->base[i].owner == s->side && s->side >= 0) && !(s->base_seen >> i & 1u)) open_n++;
        if (!open_n) s->base_seen = 0; /* alle fremden Basen besucht -> Runde von vorn */
        for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++) {
            double d = dist2d(c->own->pos, w->base[i].pos);
            if (w->base[i].owner == s->side && s->side >= 0) d += 6000.0;
            else if (w->base[i].owner >= 0) d -= 800.0; /* Gegnerbasis */
            if (i < 32 && (s->base_seen >> i & 1u)) d += 3000.0; /* schon da gewesen */
            sc[i] = d;
            for (k = n; k > 0 && sc[ord[k - 1]] > d; k--) ord[k] = ord[k - 1];
            ord[k] = i;
            n++;
        }
        if (n > 0) {
            j = (n > 1 && sc[ord[1]] < sc[ord[0]] + 2500.0) ? (s->platz & 1) : 0;
            /* W891: Wahl halten - die Reihenfolge haengt an der eigenen Lage. Wer (ungerader Platz) zur zweitnaechsten Basis fuhr, machte sie
             * damit zur naechsten und nahm im naechsten Takt die andere: Pendeln zwischen zwei Basen in entgegengesetzter Richtung
             * (Mission 9 Seite 0: B7/B9 drehten alle 5-10 s um, > 90 s bis 200 m, B6/B8 32-37 s). Ist das bisherige Basisziel noch einer
             * der beiden Kandidaten, bleibt es. */
            if (j && s->intent == BOT_INT_BASE)
                for (k = 0; k < 2; k++)
                    if (dist2d(s->goal, w->base[ord[k]].pos) < 1.0) j = k;
            best = ord[j];
            s->intent = BOT_INT_BASE;
            s->goal = w->base[best].pos;
            return;
        }
    }
    /* juengste bekannte Gegnerposition */
    for (i = 0; i < BOT_MAX_VT; i++) {
        if (!bot_enemy(c, i) || s->last_seen_tick[i] <= -100000) continue;
        if (c->tick - s->last_seen_tick[i] < 600 && c->tick - s->last_seen_tick[i] < bd) { bd = (double)(c->tick - s->last_seen_tick[i]); best = i; }
    }
    if (best >= 0) { s->intent = BOT_INT_SEARCH; s->goal = s->last_seen[best]; return; }
    for (i = 0; i < c->m->n_goals; i++) {
        if (c->m->goal_kind[i] == BOT_GOAL_SPAWN && c->m->goal_side[i] >= 0 && c->m->goal_side[i] != s->side) {
            s->intent = BOT_INT_SEARCH;
            s->goal = c->m->goal[i];
            return;
        }
    }
    s->intent = BOT_INT_SEARCH;
    s->goal.x = c->m->n_x0 + c->m->nw * c->m->n_cell * 0.5;
    s->goal.z = c->m->n_z0 + c->m->nh * c->m->n_cell * 0.5;
    s->goal.y = 0.0;
}

/* W691 Rueckzug zur Gruppe: zum naechsten gesunden Verbuendeten (>= 3/4 LP), der weiter vom Ziel weg ist als ich, und 80 m hinter ihn
 * (er steht zwischen mir und dem Ziel und deckt) - statt allein in irgendeine Deckung. 1 = Ziel gesetzt. */
static int team_fallback(bot_ctx *c, bot_vec3 *out)
{
    const bot_world *w = c->w;
    double best = 1e18, dme = dist2d(c->own->pos, c->tpos);
    int j, found = 0;
    if (!(w->valid & BOT_W_VT_HP)) return 0;
    for (j = 0; j < BOT_MAX_VT; j++) {
        const bot_vt *a = &w->vt[j];
        double d, da;
        bot_vec3 q;
        if (!bot_ally(c, j) || a->hp_max <= 0.0 || a->hp < 0.75 * a->hp_max) continue;
        da = dist2d(a->pos, c->tpos);
        d = dist2d(c->own->pos, a->pos);
        if (da < dme * 0.6 || d > 1200.0 || d >= best) continue;
        q = polar(a->pos, bearing(c->tpos, a->pos), 80.0);
        if (!point_ok(c, q)) q = a->pos;
        best = d;
        *out = q;
        found = 1;
    }
    return found;
}

/* Rueckzug ins Freie: weg vom Ziel; W804 mit Bedrohungsbild weg vom Schwerpunkt der Bedrohung (nach dps gewichtet) */
static double retreat_yaw(const bot_ctx *c)
{
    if (c->thr.valid && (c->thr.ax != 0.0 || c->thr.az != 0.0)) return bot_atan2(c->thr.ax, c->thr.az);
    return bearing(c->tpos, c->own->pos);
}

static void tactic_decide(bot_ctx *c);

void bot_tactic_update(bot_ctx *c)
{
    bot_state *s = c->s;
    fill_target(c);
    /* W731: ein neuer Befehl (bzw. das Ende der Zuordnung) wirkt sofort, nicht erst im naechsten Takt */
    if (c->tick < s->next_tactic && c->has_target == (s->target >= 0) && s->ord_seen == s->ord_tick) return;
    s->ord_seen = s->ord_tick;
    s->next_tactic = (int)c->tick + TACTIC_TICKS;
    s->leash = 1.0;
    bot_team_update(c); /* W691 */
    bot_ctc_plan(c); /* W890 (#264): CTC-Rolle vor der Zielwahl (Abfaenger bevorzugen den Traeger) */
    bot_cq_plan(c);  /* W893: Conquest-Rolle (Einnehmer, Begleiter, Verteidiger) */
    bot_threat_update(c); /* W804: Bedrohungsbild (nur Wahrgenommenes) */
    select_target(c);
    bot_comm_target(c); /* W731: ATTACK - Ziel des Fuehrers */
    fill_target(c);
    s->goal_face = 99.0;
    tactic_decide(c);
    bot_comm_post(c); /* W731: Befehl legt die Bewegung fest (Formation, Auffaechern, Rueckweg) */
    bot_sit_count(c); /* W804: Messung (nur Zaehler) */
    if (s->measure) bot_pos_count(c); /* W807: Messung Stellung (nur Zaehler) - W813: nur im Labor (s->measure), im Spiel ohne Kosten */
}

static void tactic_decide(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    double rmin = 0.0, rmax = 0.0, reff = 0.0, hpf = hp_frac(c);
    int direct, arty, snipe, n_seen, under_fire, lp, sr;
    if (!c->has_target) { s->flank_hold = 0; if (!bot_ctc_decide(c, 0) && !bot_cq_decide(c, 0)) no_target_goal(c); return; }
    /* W890 (#264): im CTC entscheidet das Modusziel vor dem Gefecht (Traeger heim, Holer am Container, Abfaenger, Leine der Verteidiger/Begleiter);
     * die Waffen feuern weiter auf das Ziel der Zielwahl. Vorher galt das CTC-Ziel nur ohne Ziel - jeder sichtbare Gegner ueberschrieb es */
    /* W893: im Conquest dasselbe fuer Einnehmer (bleibt im Radius bis zur Einnahme), Verteidiger und Begleiter */
    if (bot_ctc_decide(c, 1) || bot_cq_decide(c, 1)) { s->flank_hold = 0; return; }
    direct = has_weapon(c, 0, 0, 0, 0, 0);
    arty = has_weapon(c, 1, 0, &rmin, &rmax, &reff);
    snipe = has_weapon(c, 0, 1, 0, 0, 0);
    /* W723: im Gefecht (Ziel sichtbar in Reichweite einer Direktwaffe) zaehlen, wie viele bekannte Gegner mich sehen (Deckungswirkung);
     * dieselbe Zahl entscheidet die Ueberzahl */
    n_seen = -1;
    if (c->t_seen && p->model >= 1) {
        double rx = 0.0;
        if (has_weapon(c, 0, 0, 0, &rx, 0) >= 0 && c->tdist <= rx) {
            n_seen = seen_by(c, c->own->pos, -1);
            s->ctr.pos_n++;
            s->ctr.pos_seen += (uint32_t)n_seen;
        }
    }
    if (direct < 0 && arty < 0 && snipe < 0) { /* nichts Sinnvolles mehr: begleiten/zurueckziehen */
        s->intent = BOT_INT_RETREAT;
        /* W723: hinter die Gruppe bzw. in Deckung statt 500 m geradeaus ins Freie (mit dem Ruecken zum Ziel) */
        if (p->model >= 1 && ((c->team.valid && team_fallback(c, &s->goal)) || find_cover(c, &s->goal))) { s->ctr.ret_cover++; return; }
        s->goal = polar(c->own->pos, retreat_yaw(c), 500.0);
        s->ctr.ret_open++;
        return;
    }
    /* W685: Rueckzug nur unter Beschuss (gelockt, getroffen, Ziel schiesst auf mich) und dann 15 s - LP kommen nicht wieder,
     * der alte Rueckzug galt damit fuer den Rest des Lebens (angeschlagene Bots fuhren dauerhaft weg). Danach wieder ins
     * Gefecht; die Angst im Gefechtsmodell (1 - LP) haelt sie weiter auf Abstand. */
    under_fire = c->t_firing_at_me || ((c->w->valid & BOT_W_OWN_LOCKED_BY) && c->own->locked_by) ||
                 ((c->w->valid & BOT_W_OWN_HP) && c->own->hp_max > 0.0 && s->hp_hist[3] - s->hp_hist[0] > 0.02 * c->own->hp_max);
    /* W804 Rueckzug nach Lage (Profil w_sit, bot_threat_retreat): Kampfbilanz verloren -> zurueck, auch bei hohen LP; gewonnen -> LP-Rueckzug halten
     * (laufender Rueckzug endet) */
    lp = hpf < p->retreat_hp * AT_PRIOR[c->me->archetype].retreat && p->model >= 1 && under_fire;
    sr = bot_threat_retreat(c, lp, p->model >= 1 && under_fire);
    if (sr < 0 && c->tick < s->retreat_until) s->retreat_until = (int)c->tick;
    if ((lp && sr >= 0) || sr > 0)
        s->retreat_until = (int)c->tick + 300;
    /* W723 schlechte Lage ausser LP (mit Stellungsguete): Ueberzahl oder Munition knapp - 15 s zurueck zur Gruppe bzw. in Deckung */
    else if (sr == 0 && p->model >= 1 && p->w_pos > 0.0 && (p->feat & BOT_F_RETREAT) && under_fire && c->tick >= s->retreat_until) {
        int why = bad_spot(c, n_seen >= 0 ? n_seen : seen_by(c, c->own->pos, -1));
        if (why) {
            s->retreat_until = (int)c->tick + 300;
            if (why == 1) s->ctr.ret_outnum++;
            else s->ctr.ret_ammo++;
        }
    }
    /* W918 Rueckzug bei wenig LP (w_lowret) in W938 entfernt (Standard 0, verworfen, LOC_BOT_AI §52.3, §54) */
    if (c->tick < s->retreat_until && p->model >= 1) {
        s->intent = BOT_INT_RETREAT;
        /* W804: Lage-Rueckzug zuerst in Deckung vor allen Gegnern im Bild (find_cover mit Sicht der Bedrohung), dann hinter die Gruppe - der Punkt hinter
         * einem Verbuendeten liegt oft im Blick derselben Gegner */
        if (s->sit_lage && c->thr.valid) {
            if (find_cover(c, &s->goal) || (c->team.valid && team_fallback(c, &s->goal))) { s->ctr.ret_cover++; return; }
        } else if ((c->team.valid && team_fallback(c, &s->goal)) || find_cover(c, &s->goal)) { s->ctr.ret_cover++; return; } /* W691: hinter die Gruppe */
        s->goal = polar(c->own->pos, retreat_yaw(c), 500.0);
        s->ctr.ret_open++;
        return;
    }
    if (arty >= 0 && c->tdist >= rmin * 1.1) {
        s->intent = BOT_INT_ARTY;
        artillery_spot(c, rmin, rmax);
        return;
    }
    if (snipe >= 0) {
        double sr = 0.0;
        has_weapon(c, 0, 1, 0, 0, &sr);
        if (c->tdist > 0.3 * sr || direct < 0) {
            /* Stellung bleibt, bis Schuesse/Lock/Naehe/fehlende Sicht einen Wechsel verlangen */
            int keep = s->intent == BOT_INT_SNIPE && s->snipe_have && dist2d(s->snipe_spot, c->tpos) > 0.35 * sr &&
                       dist2d(s->snipe_spot, c->tpos) < 0.95 * sr &&
                       bot_los(c->m, s->snipe_spot, c->me->eye_h, c->tpos, c->tcaps->aim_h);
            s->intent = BOT_INT_SNIPE;
            if (keep) { s->goal = s->snipe_spot; s->eng_dist = dist2d(s->goal, c->tpos); }
            else { sniper_spot(c, sr); s->snipe_spot = s->goal; s->snipe_have = 1; }
            return;
        }
    }
    /* Deckung: gelockt und Austausch unguenstig (Lock ueber Sichtlinie brechen) */
    if (p->model >= 1 && (c->w->valid & BOT_W_OWN_LOCKED_BY) && c->own->locked_by && p->w_cover > 0.5) {
        bot_wslot rs[BOT_WSLOTS];
        double out, in;
        bot_ready_slots(c, rs); /* W717 */
        out = bot_dmg_rate_u(c->m, c->me, rs, BOT_WSLOTS, c->tcaps, c->tdist, 5.0, p->lead, c->t_seen, bot_area_use(p));
        in = enemy_dmg(c, s->target, c->tdist, c->speed);
        if (out / bmax(c->t_hp_est, 1.0) < 0.5 * in / bmax(c->me->hp * hpf, 1.0) && find_cover(c, &s->goal)) {
            s->intent = BOT_INT_COVER;
            return;
        }
    }
    eval_positions(c);
}

/* Kreisbahn um das Ziel (Flankieren/Umkreisen): erst seitlich an den Rand des Waffenbereichs, dann tangential mit
 * Radiuskorrektur bei voller Fahrt. Die Richtung bleibt, bis die Kreisbahn endet (orbit_side). */
static void steer_orbit(bot_ctx *c, double phi, double r)
{
    bot_state *s = c->s;
    double theta = bearing(c->tpos, c->own->pos), d = c->tdist, side, corr, h;
    if (s->orbit_side == 0) s->orbit_side = phi >= 0.0 ? 1 : -1;
    side = (double)s->orbit_side;
    r = bmax(r, 40.0);
    if (d > 1.8 * r) {
        bot_vec3 entry = polar(c->tpos, c->tyaw + side * (c->tcaps->arm_range + 0.5), r);
        bot_nav_steer(c, entry, c->me->v_max, 10.0);
        c->mv_kind = BOT_MV_ORBIT; /* W806 Kennzahl */
        if (!s->unstuck_phase && !c->fine) c->want_speed = c->me->v_max; /* W663: Befreiung/Feinplaner nicht ueberstimmen */
        return;
    }
    corr = bclamp(1.5 * (d - r) / r, -0.8, 0.8);
    h = theta + side * (BOT_PI / 2.0 + corr);
    bot_nav_steer(c, polar(c->own->pos, h, 60.0), c->me->v_max, 5.0);
    c->mv_kind = BOT_MV_ORBIT; /* W806 Kennzahl */
    /* W663: die Kreisbahn setzte Vollgas auch waehrend der Befreiung (rueckwaerts / langsam aus dem Wasser) - Lauf I10M2:
     * leichter VT 300 s im Fluss im 3. Gang statt im 1. */
    if (!s->unstuck_phase && !c->fine) c->want_speed = c->me->v_max;
}

/* W696 Gefechtsbewegung: am Stellungsziel mit Sicht auf das Ziel in Reichweite nicht stehen bleiben - ein stehender VT ist fuer jedes
 * ungelenkte Geschoss (Flugzeit 1-3 s) ein leichtes Ziel. Wie ein Spieler: im Winkel zum Ziel (innerhalb des Waffenarms) abwechselnd
 * vor- und zurueckfahren - Querversatz ohne teures Drehen (Rumpf nur 8-17 Grad/s), Abstand ueber vor/zurueck, Wechsel nach 1,5-4 s
 * (Zufall je Phase, Ass kuerzer), damit der Vorhalt des Gegners ins Leere zielt. Winkelseite wechselt selten (15-30 s) oder wenn der
 * Weg versperrt ist. Rekrut steht (Stufenmerkmal). 1 = Fahrbefehl gesetzt. */
static int combat_weave(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    const bot_map *m = c->m;
    /* W723: mit Stellungsguete flacher zum Ziel (bis 0,9 + 0,35 x wfl rad, hoechstens 0,75 x Armbereich) - mehr Querfahrt. Staerke hoechstens
     * 0,5: voll (immer zur Flanke, 1,25 rad) fuhr der Godlike in der Ersatzwelt offener und verlor (218:262 von 480 gegen sich ohne), mit 0,5
     * gewann das Ass gegen sich ohne 258:222 */
    double wfl = (p->feat & BOT_F_FLANKWV) ? bmin(p->w_pos, 0.5) : 0.0;
    double th = bclamp(0.6 * c->me->arm_range, 0.3, bmax(0.9, bmin(0.9 + 0.35 * wfl, 0.75 * c->me->arm_range))), err, h = 0.0, look = c->me->radius + 14.0;
    int k, ok = 0;
    if (p->model < 1 || !c->has_target || !c->t_seen || s->unstuck_phase || c->fine) return 0;
    if (s->weave_side == 0 || c->tick >= s->weave_side_until) {
        s->weave_side = (bot_rand(s->seed, c->tick, s->platz, BR_ZIG) & 1) ? 1 : -1;
        s->weave_side_until = (int)c->tick + 300 + (int)(300.0 * bot_rand01(s->seed, c->tick, s->platz, BR_ZIG + 16u));
        /* W723 Kreisen zur Flanke: vorwaerts (0,55 x v_max) traegt weiter als zurueck (0,25 x), die Winkelseite bestimmt die Drift um das Ziel -
         * mit Wahrscheinlichkeit w_pos die Seite, die vom Ziel aus gesehen zu seinem Ruecken fuehrt (vorwaerts mit Seite +1 dreht meine
         * Peilung vom Ziel aus nach links: Seite = -Vorzeichen meines Winkels zu seiner Nase) */
        s->weave_flank = 0;
        if (wfl > 0.0 && bot_rand01(s->seed, c->tick, s->platz, BR_ZIG + 48u) < wfl) {
            s->weave_side = bot_wrap(bearing(c->tpos, c->own->pos) - c->tyaw) >= 0.0 ? -1 : 1;
            s->weave_flank = 1;
        }
    }
    if (c->tick >= s->weave_until || s->weave_dir == 0) {
        double u = bot_rand01(s->seed, c->tick, s->platz, BR_ZIG + 32u);
        err = c->tdist - s->eng_dist;
        if (err > 0.25 * s->eng_dist) s->weave_dir = 1;
        else if (err < -0.25 * s->eng_dist) s->weave_dir = -1;
        else s->weave_dir = s->weave_dir > 0 ? -1 : 1;
        s->weave_until = (int)c->tick + (ACETAC(p) ? 30 + (int)(40.0 * u) : 45 + (int)(35.0 * u));
    }
    for (k = 0; k < 4 && !ok; k++) { /* Richtung, Gegenrichtung, andere Seite vor/zurueck */
        double hx, hz, px, pz;
        int i, free = 1;
        if (k == 1 || k == 3) s->weave_dir = -s->weave_dir;
        if (k == 2) { s->weave_side = -s->weave_side; s->weave_side_until = (int)c->tick + 300; s->weave_flank = 0; }
        h = bot_wrap(c->tbear + s->weave_side * th);
        hx = bot_sin(h) * s->weave_dir;
        hz = bot_cos(h) * s->weave_dir;
        px = c->own->pos.x + hx * look;
        pz = c->own->pos.z + hz * look;
        if (bot_building_hit(m, px, pz, c->me->radius) || !bot_nav_passable(m, c->me->mclass, px, pz) || !bot_ford_ok(c, px, pz)) continue;
        for (i = 0; i < BOT_MAX_VT && free; i++)
            if (i != s->platz && c->w->vt[i].present && c->w->vt[i].alive &&
                bot_hypot2(c->w->vt[i].pos.x - px, c->w->vt[i].pos.z - pz) < c->me->radius + c->m->vcaps[c->w->vt[i].type].radius + 4.0)
                free = 0;
        ok = free;
    }
    if (!ok) return 0;
    c->want_heading = h;
    c->want_speed = s->weave_dir > 0 ? (ACETAC(p) ? 0.55 : 0.45) * c->me->v_max : -0.25 * c->me->v_max;
    c->want_face = 99.0;
    c->mv_kind = BOT_MV_WEAVE; /* W806 Kennzahl */
    s->ctr.weave++;
    s->ctr.weave_flank += s->weave_flank ? 1u : 0u;
    return 1;
}

/* W918 Querversatz im Gefecht (strafe_drive, strafe_cover_side; Profil w_strafe, w_strafe_cov) in W938 entfernt (Standard 0, verworfen, LOC_BOT_AI §52.3,
 * §52.6, §54) */

/* W719 Ausrichtung im Kontakt: der Waffenarm schwenkt nur +-arm_range (2 rad) um den Rumpf. Fuehrt der Weg zu einem nahen Stellungsziel
 * (<= 300 m) vom sichtbaren Ziel weg (Scharfschuetzen-/Kiting-Stellung, Stellungswechsel, Deckung), faehrt ein Spieler rueckwaerts: der Rumpf
 * bleibt zum Ziel, der Arm erreicht es weiter, und am Stellungsziel muss er nicht erst drehen (VT 13: Rumpf 0,23 rad/s - 14 s fuer eine
 * Kehrtwende). Lauf W717 M_G4N: Scare face II 875 Ticks mit dem Ziel ausserhalb des Armbereichs, Fernrohr-Halt 1181. Nur ohne Befreiung,
 * Feinplaner, Seitenschritt; nicht beim Rueckzug unter Beschuss und nicht gegen ein nachsetzendes Ziel (dort zaehlt Tempo); Rueckwaertsgang
 * 0,27 x Hoechsttempo. */
static void face_in_contact(bot_ctx *c)
{
    bot_state *s = c->s;
    double hm = c->want_heading, vr = -c->m->vm.gear_speed[0] * c->me->v_max, rb = fabs(bot_wrap(c->own->hull_yaw - hm - BOT_PI));
    double vw = c->want_speed;
    int k, in_range = s->intent == BOT_INT_SNIPE;
    /* W806: verlangt der Kurs eine Wende im Stand (bot_nav.c corner_cap: mehr als 90 Grad -> Fahrwunsch 0, Ausrichten), zaehlt der Fahrwunsch der
     * Navigation - vorher stieg die Regel hier aus (Fahrwunsch 0), und genau dann waere rueckwaerts schneller (Gefecht Spiel: rueckwaerts 0 % der
     * Gefechts-Ticks, Navigationsgrund "Kurve" 24-29 % beim Stellungswechsel; eine Wende um 150 Grad dauert bei 0,2 rad/s 13 s) */
    /* Stufe: Ass/Godlike (Gefechtsmodell 2); der Veteran bleibt wie bisher (Turnier w1 mit Veteran: Ass-Veteran Abschussanteil 58 -> 50 %,
     * der Veteran fuhr 4 % der Gefechts-Ticks rueckwaerts, Ass/Godlike 1 %) */
    if ((s->prof.feat & BOT_F_REVSTAND) && s->prof.model >= 2 && vw < 1.0 && c->nav_why == BOT_NW_CORNER && c->want_face < 9.0) vw = c->nav_v;
    if (!c->has_target || !c->t_seen || s->prof.model < 1 || s->unstuck_phase || c->fine || c->dodge || vw < 1.0 || vr < 1.0) return;
    if (s->intent == BOT_INT_RETREAT || s->intent == BOT_INT_FOLLOW || dist2d(c->own->pos, s->goal) > 300.0) return; /* W731: Formation haelt Schritt */
    { /* setzt das Ziel nach (Annaeherung > halbe Rueckwaertsfahrt), zaehlt Abstand halten mehr als der Arm (Kiting, S11) */
        double dx = c->own->pos.x - c->tpos.x, dz = c->own->pos.z - c->tpos.z, dd = bmax(bot_hypot2(dx, dz), 1.0);
        if ((c->tvel.x * dx + c->tvel.z * dz) / dd > 0.5 * vr) return;
    }
    /* Ziel hinter der Fahrtrichtung (Rand pi/2: der Arm reicht 2 rad, waehrend der Fahrt wandert der Winkel noch; rueckwaerts haelt die
     * Wahl bis pi/2 - 0,4) und der Rumpf naeher an der Rueckwaertsrichtung als an der Fahrtrichtung - sonst kostet die Kehrtwende jetzt
     * dieselbe Zeit wie am Stellungsziel */
    if (fabs(bot_wrap(c->tbear - hm)) <= BOT_PI / 2.0 - (rb < 1.0 ? 0.4 : 0.0) || rb > fabs(bot_wrap(c->own->hull_yaw - hm))) return;
    for (k = 0; k < BOT_WSLOTS && !in_range; k++) { /* nur, wenn eine feuerbereite Waffe das Ziel erreicht */
        const bot_wslot *sl = &c->own->slot[k];
        const bot_weapon_caps *wk;
        if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || bot_slot_rounds(sl, c->m) <= 0 || !bot_slot_ready(c, k)) continue;
        wk = &c->m->wcaps[sl->weapon];
        in_range = wk->usable && !wk->indirect && c->tdist <= wk->r_max && c->tdist >= wk->r_min;
    }
    if (!in_range) return;
    c->want_heading = bot_wrap(hm + BOT_PI);
    c->want_speed = -bmin(vw, vr);
    c->want_face = 99.0; /* W806: nicht mehr im Stand ausrichten */
    c->mv_kind = BOT_MV_REV; /* W806 Kennzahl */
    s->ctr.face_rev++;
}

/* W918 Block 7 (Profil w_armface, LOC_BOT_AI §52.11): Rumpf zum Ziel im Kontakt. Der Arm schwenkt nur +-arm_range um den Rumpf, der Rumpf folgt in
 * Fahrt dem Kurs. Liegt das sichtbare Ziel (Direktwaffe bereit, in Reichweite) von der Fahrtrichtung aus ausserhalb des Armbereichs, haelt der Bot
 * ohne Lock das Feuer ("arm"; W921 §53.1: ohne Lock 17 % der Kontaktzeit, dann nur 10 % Abzug, 83 % davon Ziel ausserhalb des Arms). Ein Spieler
 * faehrt dann schraeg: der Kurs wird hoechstens BOT_ARMFACE_MAX x w_armface rad zum Ziel hin abgelenkt, gerade so weit, dass das Ziel mit
 * BOT_ARMFACE_MARGIN Rand im Armbereich liegt - die Fahrt bleibt (Fortschritt cos(Ablenkung)). Seite mit Hysterese (am Ziel genau hinten
 * kippt das Vorzeichen), freie Bahn wie der Querversatz. Nicht beim Rueckzug, Befehl, Container, im Einnahme-Radius, rueckwaerts, beim
 * Ausweichen/Befreien/Feinplaner. Kein Zufall, kein Planer: einige Winkel und ein Passierbarkeitstest je Tick, nur im Kontakt. */
static void arm_face(bot_ctx *c)
{
    bot_state *s = c->s;
    double rmx = 0.0, lim, rh, need, h, px, pz, look = c->me->radius + 14.0;
    int i, side, free = 1;
    if (s->prof.w_armface <= 0.0 || s->prof.model < 1 || !c->has_target || !c->t_seen) return;
    if (s->unstuck_phase || c->fine || c->dodge || c->want_speed < 1.0 || c->want_face < 9.0 || c->mv_kind == BOT_MV_REV) return;
    if (s->intent == BOT_INT_RETREAT || s->intent == BOT_INT_FOLLOW || s->intent == BOT_INT_CONTAINER || bot_cq_holding(c)) return;
    if (has_weapon(c, 0, 0, 0, &rmx, 0) < 0 || c->tdist > rmx) return;
    lim = c->me->arm_range - BOT_ARMFACE_MARGIN;
    rh = bot_wrap(c->tbear - c->want_heading);
    if (fabs(rh) <= lim) { s->af_side = 0; return; }
    need = fabs(rh) - lim;
    if (need > BOT_ARMFACE_MAX * bclamp(s->prof.w_armface, 0.0, 1.0)) { s->ctr.af_far++; return; }
    side = rh > 0.0 ? 1 : -1;
    if (s->af_side && c->tick < s->af_until && side != s->af_side) { /* Hysterese: Ziel nahe hinten - die bisherige Seite halten */
        side = s->af_side;
        need = 2.0 * BOT_PI - fabs(rh) - lim; /* Ablenkung ueber die andere Seite (ueber hinten) */
        if (need > BOT_ARMFACE_MAX * bclamp(s->prof.w_armface, 0.0, 1.0)) { side = rh > 0.0 ? 1 : -1; need = fabs(rh) - lim; }
    }
    h = bot_wrap(c->want_heading + side * need);
    px = c->own->pos.x + bot_sin(h) * look;
    pz = c->own->pos.z + bot_cos(h) * look;
    if (bot_building_hit(c->m, px, pz, c->me->radius) || !bot_nav_passable(c->m, c->me->mclass, px, pz) || !bot_ford_ok(c, px, pz)) free = 0;
    for (i = 0; i < BOT_MAX_VT && free; i++)
        if (i != s->platz && c->w->vt[i].present && c->w->vt[i].alive &&
            bot_hypot2(c->w->vt[i].pos.x - px, c->w->vt[i].pos.z - pz) < c->me->radius + c->m->vcaps[c->w->vt[i].type].radius + 4.0)
            free = 0;
    if (!free) { s->ctr.af_block++; return; }
    if (side != s->af_side) { s->af_side = side; s->af_until = (int)c->tick + 100; }
    c->want_heading = h;
    s->ctr.af_ticks++;
}

/* Bewegung je Absicht (jeden Tick) */
void bot_tactic_move(bot_ctx *c)
{
    bot_state *s = c->s;
    double vmax = c->me->v_max, arrive = 25.0;
    double speed = vmax;
    c->want_face = 99.0;
    switch (s->intent) {
    case BOT_INT_ATTACK:
    case BOT_INT_FLANK: {
        double phi = c->has_target ? bot_wrap(bearing(c->tpos, c->own->pos) - c->tyaw) : 0.0;
        int orbit = c->has_target && s->prof.model >= 1 &&
                    (s->intent == BOT_INT_FLANK ||
                     (fabs(phi) > c->tcaps->arm_range - 0.05 && c->tdist < s->eng_dist * 1.6 && s->eng_dist < c->tcaps->arm_range * 1e9));
        if (orbit) { steer_orbit(c, phi, s->eng_dist); break; }
        s->orbit_side = 0;
        bot_nav_steer(c, s->goal, speed, 30.0);
        if (c->has_target && dist2d(c->own->pos, s->goal) < 60.0) { /* W696: in Reichweite mit Sicht -> Gefechtsbewegung */
            double rmx = 0.0;
            if (has_weapon(c, 0, 0, 0, &rmx, 0) >= 0 && c->tdist <= rmx && combat_weave(c)) break;
        }
        /* am Ziel: Rumpf zum Ziel drehen, wenn der Arm es nicht erreicht (Schwerer dreht zur Bedrohung) */
        if (c->has_target && dist2d(c->own->pos, s->goal) < 60.0) {
            double rel = fabs(bot_wrap(c->tbear - c->own->hull_yaw));
            double lim = ACETAC(&s->prof) ? c->me->arm_range * 0.5 : c->me->arm_range * 0.85;
            if (rel > lim) c->want_face = c->tbear;
        }
        break;
    }
    case BOT_INT_SNIPE:
        bot_nav_steer(c, s->goal, speed, 20.0);
        if (dist2d(c->own->pos, s->goal) < 25.0) {
            c->want_speed = 0.0;
            if (c->has_target) c->want_face = c->tbear;
        }
        break;
    case BOT_INT_ARTY:
        bot_nav_steer(c, s->goal, speed, 30.0);
        if (dist2d(c->own->pos, s->goal) < 35.0) { c->want_speed = 0.0; if (c->has_target) c->want_face = c->tbear; }
        break;
    case BOT_INT_COVER:
    case BOT_INT_RETREAT:
        bot_nav_steer(c, s->goal, speed, 20.0);
        if (c->has_target && dist2d(c->own->pos, s->goal) < 25.0) c->want_face = c->tbear;
        break;
    case BOT_INT_CONTAINER: /* W890: volle Fahrt; Holer fahren ueber den Container (Aufnahme beim Beruehren), Traeger bis an die Basismitte */
        c->nav_exact = s->ctc_role == BOT_CTC_FETCH; /* ueber den Container fahren (Aufnahme beim Beruehren) */
        bot_nav_steer(c, s->goal, speed, bot_ctc_arrive(c));
        c->nav_exact = 0;
        break;
    case BOT_INT_BASE: /* W663: liegt die Mitte in einem Gebaeude, kuerzt bot_nav_steer die Ankunft (Raster) */
        bot_nav_steer(c, s->goal, speed, bot_cq_arrive(c));
        if (bot_cq_holding(c)) { /* W893: Einnehmer/Verteidiger im Radius - stehen bleiben (Verlassen setzt den Fortschritt auf 0), zum Ziel drehen */
            c->want_speed = 0.0;
            if (c->has_target) c->want_face = c->tbear;
        }
        break;
    case BOT_INT_FOLLOW: /* W731: Befehl eines Fuehrers */
        bot_comm_move(c);
        break;
    default:
        /* W691: Vorruecken (Veteran+) mit voller Fahrt - den Kampf suchen; Zusammenhalt nimmt beim Spitzenreiter Tempo heraus */
        if (s->prof.model >= 1 && (s->intent == BOT_INT_SEARCH || s->intent == BOT_INT_ESCORT)) {
            double f = s->intent == BOT_INT_SEARCH ? s->leash : 1.0;
            if (f < 0.999) { s->ctr.cohes++; s->cohes_ticks++; }
            bot_nav_steer(c, s->goal, speed * f, 40.0);
        } else bot_nav_steer(c, s->goal, speed * 0.85, 40.0);
        break;
    }
    face_in_contact(c); /* W719 */
    arm_face(c); /* W918 Block 7 */
    if (c->want_speed < 0.3 && c->want_face >= 9.0 && c->has_target) {
        double rel = fabs(bot_wrap(c->tbear - c->own->hull_yaw));
        if (rel > c->me->arm_range * 0.8) c->want_face = c->tbear;
    }
}

/* W702 Neustart an der vordersten sinnvollen Basis (LOC_RESPAWN §4.3, W703): wie ein Spieler auf der STANDBY-Karte - eigene Basis,
 * die nicht gerade erobert wird (Fortschritt eines Gegners > 0 kippt die Wahl ohnehin), am naechsten an der Mitte der Front-Achse
 * (eigene <-> gegnerische Basen, W699 front_axis): dort treffen sich die Seiten; eine Basis jenseits der Mitte (naeher am Gegner)
 * gewinnt nur, wenn sie der Mitte naeher liegt. Nur Kartenwissen und Basenbesitz, keine Gegnerpositionen. Rekrut nimmt den Zeiger
 * (Stufenmerkmal, bisheriges Verhalten). W699: der Neustart an der Heimatbasis begrenzte Kontakt und Munitionsverbrauch. */
int bot_respawn_base(const bot_state *s, const bot_world *w, const bot_map *map)
{
    bot_ctx c;
    bot_vec3 o, e, mid;
    double best = 1e18;
    int i, pick = -1;
    if (!s || !w || !map || s->prof.model < 1 || s->side < 0 || !(w->valid & BOT_W_BASES)) return -1;
    memset(&c, 0, sizeof c);
    c.w = w;
    c.m = map;
    c.s = (bot_state *)s; /* front_axis liest nur */
    if (!front_axis(&c, &o, &e)) return -1;
    mid.x = 0.5 * (o.x + e.x);
    mid.z = 0.5 * (o.z + e.z);
    mid.y = 0.0;
    for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++) {
        double d;
        if (w->base[i].owner != s->side || w->base[i].cap_enemy > 0) continue;
        d = dist2d(w->base[i].pos, mid);
        if (d < best - 1e-6) { best = d; pick = i; }
    }
    return pick;
}

/* W727 (#223, Tester: "respawns in the same location ... spawn killed it at least 7 times"): eigenes Erleben je Leben. Ein Leben beginnt
 * mit dem ersten KI-Tick nach einer Luecke (in STANDBY laeuft die KI nicht; das Spiel rueckt fruehestens 200 Ticks nach dem Tod aus) bzw. mit
 * dem ersten Tick der Mission; Ausrueck-Basis = naechste Basis in BOT_RSP_BASE_R (Spawnkreis 35 m, LOC_RESPAWN §1.4). Stirbt der Bot
 * hoechstens BOT_RSP_EARLY_S nach dem Ausruecken und hoechstens BOT_RSP_EARLY_M von der Ausrueck-Basis (ohne Basenliste: vom Ausrueckpunkt),
 * wartete dort jemand auf ihn: die Basis gilt BOT_RSP_AVOID_S lang als heiss (bot_respawn_plan). Nur eigene Lage und eigener Zustand. */
void bot_respawn_track(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_world *w = c->w;
    int i;
    if (!(w->valid & BOT_W_OWN_POS)) return;
    if (c->tick - s->last_tick > BOT_LIFE_GAP) { /* neues Leben */
        double bd = BOT_RSP_BASE_R;
        if (s->last_tick > -100000) { s->ctr.mar_dead_sum += (uint32_t)(c->tick - s->last_tick); s->ctr.mar_dead_n++; } /* W732 Kennzahl */
        s->life_t0 = (int)c->tick;
        s->life_pos = c->own->pos;
        s->life_base = -1;
        s->life_dead = 0;
        s->life_flags = 0;
        s->ctr.rsp_lives++;
        if (w->valid & BOT_W_BASES)
            for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++) {
                double d = dist2d(c->own->pos, w->base[i].pos);
                if (d < bd && w->base[i].gi >= 0 && w->base[i].gi < BOT_MAX_BASES) { bd = d; s->life_base = w->base[i].gi; }
            }
    }
    if (s->life_t0 < 0) return;
    if (!(s->life_flags & 2) && (w->valid & BOT_W_COCKPIT) && c->own->cockpit.running) { /* Kennzahl: Startsequenz im Stand */
        s->life_flags |= 2;
        s->ctr.rsp_start_sum += (uint32_t)(c->tick - s->life_t0);
        s->ctr.rsp_start_n++;
    }
    if (!(s->life_flags & 1) && !s->life_dead && c->tick - s->life_t0 >= (int64_t)(BOT_RSP_EARLY_S / BOT_TICK_S)) { /* Kennzahl: Weg */
        s->life_flags |= 1;
        s->ctr.rsp_d40_sum += (uint32_t)dist2d(c->own->pos, s->life_pos);
        s->ctr.rsp_d40_n++;
    }
    if (!s->life_dead && (w->valid & BOT_W_OWN_WRECK) && w->own.wreck) { /* zerstoert: frueh und nah an der Ausrueck-Basis? */
        bot_vec3 ref = s->life_pos;
        s->life_dead = 1;
        bot_sit_death(c); /* W804: Messung (nur Zaehler) */
        for (i = 0; s->life_base >= 0 && i < w->n_bases && i < BOT_MAX_BASES; i++)
            if (w->base[i].gi == s->life_base) ref = w->base[i].pos;
        if (c->tick - s->life_t0 <= (int64_t)(BOT_RSP_EARLY_S / BOT_TICK_S) && dist2d(c->own->pos, ref) <= BOT_RSP_EARLY_M) {
            int until = (int)c->tick + (int)(BOT_RSP_AVOID_S / BOT_TICK_S);
            s->ctr.rsp_early++;
            s->rsp_hot_until = until;
            s->rsp_hot_pos = s->life_pos;
            if (s->life_base >= 0) s->rsp_avoid_until[s->life_base] = until;
        }
    }
}

/* W727: Team-Sicht - ein lebender Verbuendeter sieht gerade einen Gegner (Sichtweite + Sichtlinie wie bot_sense_update), der hoechstens
 * BOT_RSP_TEAM_M von p steht. Kein Wallhack: nur was das Team sieht. */
static int team_sees_near(const bot_ctx *c, bot_vec3 p)
{
    const bot_world *w = c->w;
    const bot_map *m = c->m;
    double wh = m->vm.weapon_height, th = m->vm.target_height, vr = m->vm.view_range;
    int i, j;
    if (!(w->valid & BOT_W_VTS)) return 0;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *e = &w->vt[i];
        if (!bot_enemy(c, i) || dist2d(e->pos, p) > BOT_RSP_TEAM_M) continue;
        for (j = 0; j < BOT_MAX_VT; j++) {
            const bot_vt *a = &w->vt[j];
            if (bot_ally(c, j) && dist2d(a->pos, e->pos) <= vr && bot_los(m, a->pos, wh, e->pos, th)) return 1;
        }
    }
    return 0;
}

/* W727 (#223) Neustart-Plan (STANDBY), Regeln LOC_BOT_AI §20:
 *  1. Gedaechtnis: eine Basis mit fruehem Tod (bot_respawn_track) wird gemieden, solange es eine andere waehlbare eigene Basis gibt.
 *  2. Team-Sicht: sieht ein Verbuendeter einen Gegner <= BOT_RSP_TEAM_M an einer Basis, kostet sie BOT_RSP_TEAM_PEN in der W702-Wahl
 *     (Abstand zur Frontmitte).
 *  3. Ohne Alternative (gewaehlte Basis heiss, keine kalte waehlbar; Battle Royal/CTC: letzter Ausrueckpunkt heiss): 1..3 Ausrueck-Zyklen
 *     warten (Battle Royal: Zufall im 600-Tick-Zyklus, dort rueckt das Spiel spaetestens bei 0 aus), Zufall aus Seed und Phase - der
 *     Ausrueckpunkt selbst ist im Spiel fest (Basis + Platz, LOC_RESPAWN §1.4), nur der Zeitpunkt ist frei. Warten kostet im Conquest keine
 *     Punkte (abgebucht wird beim Ausruecken), nur Zeit; nicht in den letzten 90 s.
 *  4. Rekrut: Zeiger und sofort (Stufenmerkmal). */
int bot_respawn_plan(bot_state *s, const bot_world *w, const bot_map *map, int64_t tick, int *base)
{
    bot_ctx c;
    int i, pick = -1, old, hot = 0, alt = 0;
    if (base) *base = -1;
    if (!s || !w || !map || !base) return 0;
    if (s->rsp_sb_t0 < 0 || s->rsp_sb_t0 < s->life_t0) { /* neue STANDBY-Phase (nach einem Leben) */
        s->rsp_sb_t0 = (int)tick;
        s->rsp_hold_until = -1;
        s->rsp_released = 0;
        s->rsp_flags = 0;
        s->rsp_phase++;
    }
    if (s->prof.model < 1) return 0;
    memset(&c, 0, sizeof c);
    c.w = w;
    c.m = map;
    c.s = s;
    c.tick = tick;
    old = bot_respawn_base(s, w, map);
    if ((w->valid & BOT_W_BASES) && s->side >= 0) {
        bot_vec3 o, e, mid;
        double best = 1e18;
        int axis = front_axis(&c, &o, &e), hot_i[BOT_MAX_BASES];
        mid.x = 0.5 * (o.x + e.x);
        mid.z = 0.5 * (o.z + e.z);
        mid.y = 0.0;
        for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++) {
            const bot_base *b = &w->base[i];
            int av, tm;
            double d;
            hot_i[i] = 0;
            if (b->owner != s->side || b->cap_enemy > 0) continue;
            av = b->gi >= 0 && b->gi < BOT_MAX_BASES && s->rsp_avoid_until[b->gi] > tick;
            tm = team_sees_near(&c, b->pos);
            hot_i[i] = 1 | (av ? 2 : 0) | (tm ? 4 : 0);
            d = axis ? dist2d(b->pos, mid) : dist2d(b->pos, s->life_pos); /* ohne Achse: nahe dem letzten Ausrueckpunkt (meist der Zeiger) */
            d += (tm ? BOT_RSP_TEAM_PEN : 0.0) + (av ? 1e7 : 0.0);
            if (d < best - 1e-6) { best = d; pick = i; }
        }
        if (pick >= 0) {
            hot = (hot_i[pick] & 6) != 0;
            for (i = 0; i < w->n_bases && i < BOT_MAX_BASES; i++)
                if (i != pick && hot_i[i] == 1) alt = 1;
            if (old >= 0 && old != pick && old < BOT_MAX_BASES) { /* Kennzahl: wovor ist die Wahl ausgewichen (einmal je Phase) */
                if ((hot_i[old] & 2) && !(s->rsp_flags & 1)) { s->rsp_flags |= 1; s->ctr.rsp_avoid++; }
                else if ((hot_i[old] & 4) && !(hot_i[old] & 2) && !(s->rsp_flags & 2)) { s->rsp_flags |= 2; s->ctr.rsp_team++; }
            }
            *base = pick;
        }
    } else if (s->life_t0 >= 0) { /* ohne Basenliste (Battle Royal, CTC): der letzte Ausrueckpunkt */
        hot = s->rsp_hot_until > tick || team_sees_near(&c, s->life_pos);
    }
    if (!hot || alt || s->rsp_released || ((w->valid & BOT_W_TIME) && w->time_left >= 0.0 && w->time_left < 90.0)) {
        if (s->rsp_hold_until >= 0) s->rsp_released = 1;
        return 0;
    }
    if (s->rsp_hold_until < 0) {
        uint32_t r = bot_rand(s->seed, s->rsp_phase, s->platz, BR_RESPAWN);
        if ((w->valid & BOT_W_MODE) && w->mode == BOT_MODE_FFA) s->rsp_hold_until = s->rsp_sb_t0 + 100 + (int)(r % 460u);
        else s->rsp_hold_until = s->rsp_sb_t0 + 201 * (1 + (int)(r % (uint32_t)BOT_RSP_HOLD_MAX_CYC));
        if (!(s->rsp_flags & 4)) { s->rsp_flags |= 4; s->ctr.rsp_hold++; }
    }
    if (tick >= s->rsp_hold_until) { s->rsp_released = 1; return 0; }
    s->ctr.rsp_hold_ticks++;
    return 1;
}
