/* bot_range.c - W810 BOT-RANGE: Kampfentfernung nach Waffe (LOC_BOT_AI §41).
 *
 * Messung im Spiel (W810, Turnier gespiegelt, Zeilen `LOCBOT: Waffendistanz`/`Wunschdistanz`): Kanone/MG/Sturmgewehr treffen fast nur unter 450 m
 * (Kanone 25/16/2/0 % je Band <300/<450/<600/<800 - das Trefferbild der KI sagt dort 48/16/3/0 %), die Haubitze ab 1000 m mit 60-80 %, Lenkraketen
 * trafen Bots nie (Chaff, W738). Die Stellungswahl legt ihre Baender an die Waffe mit dem groessten dps x r_eff - bei Lenkrakete + Kanone an die
 * Lenkrakete (r_eff 1360 m): der VT stand auf 800-1360 m, wo nur die Rakete reicht, und die taeuschte der Gegner.
 *
 * Die gewaehlte Gefechtsdistanz (eng_dist) liegt fuer Nahwaffen schon heute in 85 % der Angriffs-Takte unter 150 m (naechstes Band 0,35 x r_eff); wer
 * im selben Gefecht auf die groesste Entfernung mit 75 % des besten Austauschs zurueckging (~200 m, Variante 2), traf weniger und wurde oefter
 * getroffen (A/B Godlike 2:4, Schadensanteil 42 %, LOC_BOT_AI §41). Der Baustein greift darum nur dort, wo die Stellungswahl nachweislich falsch
 * rechnet - sonst bitgleich:
 *  1. Lenkwaffe gegen einen Gegner, den ich selbst Chaff werfen sah: Lenkwaffen zaehlen nur mit (1 - BOT_RANGE_CHAFF); die Wunschentfernung (groesste
 *     Entfernung mit (1 - BOT_RANGE_TOL) des besten Austauschs) liegt dann auf der Weite der uebrigen Waffen und geht als Band an die Stellungswahl.
 *  2. Weite Waffe gegen eine beobachtete kuerzere: knapp ausserhalb seiner Reichweite (1,1 x r_max), wenn dort BOT_RANGE_SAFE des besten Austauschs
 *     bleibt; naehere Baender entfallen. Seine Wirkung aus der beobachteten Waffe ohne den W804-Boden (halbe Vorannahme seines Typs).
 * Austausch = eigene Wirkung je Ziel-LP - Angst x seine Wirkung je eigene LP (Gewichte der Stellungswahl). Nur Wahrgenommenes, keine Zufallszahl.
 */
#include "bot_internal.h"

/* Dosierung je Stufe 0..1 (0 = wie vorher: kein Band, Bewertung unveraendert) */
double bot_range_use(const bot_profile *p)
{
    if (!(p->feat & BOT_F_RANGE) || p->model < 1) return 0.0;
    return bclamp(p->w_range, 0.0, 1.0);
}

/* Eigene Wirkung je s auf das Ziel bei Distanz d (wie bot_dmg_rate_u: beste Haupt- + beste Nebenwaffe) mit dem Zielfehler unter Lock; Lenkwaffen gegen
 * ein Ziel mit beobachtetem Chaff x (1 - BOT_RANGE_CHAFF) */
double bot_range_rate(const bot_ctx *c, const bot_wslot *rs, double d, double v_cross)
{
    const bot_profile *p = &c->s->prof;
    double best_main = 0.0, best_sub = 0.0, u = bot_area_use(p);
    int k, chaff = c->s->target >= 0 && ((c->s->chaff_seen >> c->s->target) & 1u);
    for (k = 0; k < BOT_WSLOTS; k++) {
        const bot_wslot *sl = &rs[k];
        const bot_weapon_caps *wc;
        double r;
        if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons) continue;
        if (sl->mag <= 0 && sl->reserve <= 0) continue;
        wc = &c->m->wcaps[sl->weapon];
        if (!wc->usable) continue; /* wie die Stellungswahl (bot_dmg_rate_u mit seen 1): die Sichtlinie bewertet eval_positions je Stellung */
        bot_p_hit_u(wc, d, v_cross, p->lead, BOT_RANGE_AIM, 0.0, c->tcaps->radius, u, &r);
        if (wc->guided && chaff) r *= 1.0 - BOT_RANGE_CHAFF;
        r *= wc->dps;
        if (k < 3) { if (r > best_main) best_main = r; }
        else if (r > best_sub) best_sub = r;
    }
    return best_main + best_sub;
}

/* Wirkung des Ziels je s auf mich: beobachtete Waffe ohne den Boden aus der Vorannahme (W804 bot_enemy_dmg_u nimmt mindestens die halbe Vorannahme
 * seines Typs) - fuer die Entfernung zaehlt, wie weit die Waffe reicht, die ich ihn feuern sah; unbeobachtet die Vorannahme wie W804. Mit Boden
 * lohnte "knapp ausserhalb seiner Reichweite" nie: S11/S75B (weite Waffe gegen MG) fuhr der Bot in die MG-Reichweite. */
static double enemy_rate(const bot_ctx *c, double d, double v_cross)
{
    int e = c->s->target;
    uint16_t ow = c->s->obs_weapon[e];
    if (ow != BOT_NONE && ow < c->m->n_weapons) {
        bot_wslot sl[1];
        sl[0].weapon = ow;
        sl[0].mag = 1;
        sl[0].reserve = 0;
        return bot_dmg_rate_u(c->m, &c->m->vcaps[c->w->vt[e].type], sl, 1, c->me, d, v_cross, 0.5, 1, 0.0);
    }
    return bot_enemy_dmg_u(c, e, d, v_cross, 0.0);
}

/* Wunschentfernung zum Ziel (m), 0 = keine (keine Wirkung oder Austausch nirgends positiv), negativ = ausserhalb seiner Reichweite halten (Betrag). aggr/fear = Gewichte der Stellungswahl, my_hp eigene LP */
double bot_range_want(bot_ctx *c, const bot_wslot *rs, double aggr, double fear, double my_hp)
{
    double dmin = 1e9, dmax = 0.0, best = 0.0, step, want, tv = bot_hypot2(c->tvel.x, c->tvel.z), vme = c->me->v_max * 0.3, fv[BOT_RANGE_STEPS];
    int k, n, gm = 0, chaff = (c->s->chaff_seen >> c->s->target) & 1u, outr = 0;
    uint16_t ow = c->s->obs_weapon[c->s->target];
    for (k = 0; k < BOT_WSLOTS; k++) {
        const bot_weapon_caps *wc;
        if (rs[k].weapon == BOT_NONE || rs[k].weapon >= c->m->n_weapons || (rs[k].mag <= 0 && rs[k].reserve <= 0)) continue;
        wc = &c->m->wcaps[rs[k].weapon];
        if (!wc->usable) continue; /* wie die Stellungswahl (bot_dmg_rate_u mit seen 1): die Sichtlinie bewertet eval_positions je Stellung */
        dmin = bmin(dmin, wc->r_min);
        dmax = bmax(dmax, wc->r_max);
        gm |= wc->guided;
    }
    if (dmax <= 0.0) return 0.0;
    if (bot_range_use(&c->s->prof) <= 0.0) return 0.0;
    /* Fall 2 nur, wenn seine beobachtete direkte Waffe kuerzer reicht als meine */
    outr = ow != BOT_NONE && ow < c->m->n_weapons && !c->m->wcaps[ow].indirect && c->m->wcaps[ow].r_max * 1.1 < dmax;
    if (!(gm && chaff) && !outr) return 0.0; /* weder Fall 1 noch Fall 2: Stellungswahl wie bisher */
    if (gm && chaff) c->s->ctr.rg_gm++;
    dmin = bmax(dmin + 30.0, 50.0);
    if (dmax <= dmin) return 0.0;
    step = (dmax - dmin) / (double)(BOT_RANGE_STEPS - 1);
    for (n = 0; n < BOT_RANGE_STEPS; n++) {
        double d = dmin + step * (double)n, out, in;
        fv[n] = -1.0;
        out = bot_range_rate(c, rs, d, tv * 0.7 + 0.3 * vme) / bmax(c->t_hp_est, 1.0);
        if (out <= 0.0) continue;
        in = enemy_rate(c, d, vme) / my_hp;
        fv[n] = aggr * out - fear * in;
        if (fv[n] > best) best = fv[n];
    }
    if (best <= 0.0) return 0.0;
    for (n = BOT_RANGE_STEPS - 1; n > 0; n--) /* groesste Entfernung mit (1 - TOL) des Bestwerts */
        if (fv[n] >= (1.0 - BOT_RANGE_TOL) * best) break;
    want = dmin + step * (double)n;
    if (outr) { /* Fall 2: knapp ausserhalb seiner Reichweite, wenn dort BOT_RANGE_SAFE des Bestwerts bleibt - nie naeher als Fall 1; negativ = halten */
        double edge = c->m->wcaps[ow].r_max * 1.1;
        for (n = 0; n < BOT_RANGE_STEPS; n++)
            if (dmin + step * (double)n >= edge && fv[n] >= BOT_RANGE_SAFE * best) return -bmax(gm && chaff ? want : 0.0, dmin + step * (double)n);
    }
    return gm && chaff ? want : 0.0;
}

/* Band der Wunschentfernung an die Stellungswahl (bands hat Platz fuer BOT_RANGE_BANDS); Baender unter 0,85 x w x Wunschentfernung entfallen (Godlike
 * 0,85, Ass 0,72, Veteran 0,43 x Wunsch; ausserhalb seiner Reichweite halten 0,95 x w) - nicht, wenn ein Band schon innerhalb 10 % liegt; -> neue Anzahl */
int bot_range_bands(bot_ctx *c, double want, double w, double rmin, double *bands, int nb)
{
    int b, k = 0, keep = want < 0.0;
    want = fabs(want);
    if (w <= 0.0 || want <= 0.0) return nb;
    want = bmax(want, rmin + 30.0);
    c->s->ctr.rg_n++;
    c->s->ctr.rg_sum += (uint32_t)(want + 0.5);
    if (want < c->tdist - 100.0) c->s->ctr.rg_in++;
    else if (want > c->tdist + 100.0) c->s->ctr.rg_out++;
    for (b = 0; b < nb; b++) /* naehere Baender entfallen */
        if (bands[b] >= (keep ? 0.95 : 0.85) * w * want) bands[k++] = bands[b]; /* Abstand halten: auch die Baender knapp darunter */
    nb = k;
    for (b = 0; b < nb; b++)
        if (fabs(bands[b] - want) <= 0.1 * want) return nb;
    if (nb < BOT_RANGE_BANDS) bands[nb++] = want;
    return nb;
}

/* Wirkung einer Stellung (Ziel-LP je s): nur gegen ein Ziel mit gesehenem Chaff und mit bereiter Lenkwaffe (Fall 1) Anteil w mit der eigenen Wirkung aus
 * bot_range_rate statt der des Referenzmodells, sonst unveraendert */
double bot_range_out(const bot_ctx *c, const bot_wslot *rs, double d, double v_cross, double out, double w)
{
    int k, gm = 0;
    if (w <= 0.0 || c->s->target < 0 || !((c->s->chaff_seen >> c->s->target) & 1u)) return out;
    for (k = 0; k < BOT_WSLOTS && !gm; k++)
        gm = rs[k].weapon != BOT_NONE && rs[k].weapon < c->m->n_weapons && (rs[k].mag > 0 || rs[k].reserve > 0) && c->m->wcaps[rs[k].weapon].guided;
    if (!gm) return out;
    return (1.0 - w) * out + w * bot_range_rate(c, rs, d, v_cross) / bmax(c->t_hp_est, 1.0);
}
