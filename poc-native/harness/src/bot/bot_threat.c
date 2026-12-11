/* bot_threat.c - W804 BOT-AWARENESS: Lagebewusstsein (LOC_BOT_AI §35).
 *
 * Messung gegen die Wahrheit des Weltbilds (bot_sit_count, bot_sit_death): nur Zaehler, keine Entscheidung. Die Wahrheit (exakte LP der Gegner,
 * Lock-Maske, Arm-Richtung aller VTs) wird hier nur gezaehlt - die Entscheidungen sehen sie nie.
 */
#include "bot_internal.h"


/* Gegner-Schaden je s auf mich bei Distanz d: beobachtete Waffe (mindestens die halbe Vorannahme), sonst Vorannahme seines Typs (Fairness §6);
 * u = Flaechenwirkung nach Stufe (W800, 0 = alte Annahme) */
double bot_enemy_dmg_u(const bot_ctx *c, int e, double d, double v_cross, double u)
{
    const bot_vt_caps *ec = &c->m->vcaps[c->w->vt[e].type];
    uint16_t ow = c->s->obs_weapon[e];
    if (ow != BOT_NONE && ow < c->m->n_weapons) {
        bot_wslot sl[1];
        double obs, pri;
        sl[0].weapon = ow;
        sl[0].mag = 1;
        sl[0].reserve = 0;
        obs = bot_dmg_rate_u(c->m, ec, sl, 1, c->me, d, v_cross, 0.5, 1, u);
        pri = bot_dmg_rate(c->m, ec, 0, 0, c->me, d, v_cross, 0.5, 1);
        return bmax(obs, 0.5 * pri);
    }
    return bot_dmg_rate(c->m, ec, 0, 0, c->me, d, v_cross, 0.5, 1);
}

/* Messung: Gegner j ist (Wahrheit) auf mir - in seiner Reichweite (beobachtete Waffe bzw. Typ), Sichtlinie (eigene Sicht, symmetrisch genaehert) und er
 * lockt mich oder sein Arm zeigt auf mich */
static int truth_on_me(const bot_ctx *c, int j)
{
    const bot_vt *v = &c->w->vt[j];
    double d = dist2d(v->pos, c->own->pos), r = c->m->vcaps[v->type].prior_rmax;
    uint16_t ow = c->s->obs_weapon[j];
    if (!bot_enemy(c, j) || !((c->s->seen >> j) & 1u)) return 0;
    if (ow != BOT_NONE && ow < c->m->n_weapons) r = bmax(r, c->m->wcaps[ow].r_max);
    if (d > r) return 0;
    if ((c->w->valid & BOT_W_OWN_LOCKED_BY) && ((c->own->locked_by >> j) & 1u)) return 1;
    return (c->w->valid & BOT_W_VT_AIM) && fabs(bot_wrap(bearing(v->pos, c->own->pos) - v->aim_yaw)) < 0.08 + 6.0 / bmax(d, 10.0);
}

static double truth_hp(const bot_ctx *c, int j)
{
    const bot_vt *v = &c->w->vt[j];
    if (!(c->w->valid & BOT_W_VT_HP) || v->hp_max <= 0.0) return 1.0;
    return bclamp(v->hp / v->hp_max, 0.0, 1.0);
}

/* Messung je Taktik-Takt (nach der Entscheidung): Rueckzug-Beginn (unnoetig?), Kreuzfeuer, Zielwahl gegen die Wahrheit */
void bot_sit_count(bot_ctx *c)
{
    bot_state *s = c->s;
    bot_counters *q = &s->ctr;
    double rmax = 0.0, myhp = 1.0, brg[BOT_MAX_VT];
    int j, k, n_eng = 0, cross = 0, lock_any = 0, lock_tgt = 0, n_in = 0, low = -1, top = -1;
    double low_hp = 2.0, top_thr = -1.0;
    if ((c->w->valid & BOT_W_OWN_HP) && c->own->hp_max > 0.0) myhp = bclamp(c->own->hp / c->own->hp_max, 0.0, 1.0);
    for (j = 0; j < BOT_MAX_VT; j++)
        if (truth_on_me(c, j)) brg[n_eng++] = bearing(c->own->pos, c->w->vt[j].pos);
    for (j = 0; j < n_eng && !cross; j++)
        for (k = j + 1; k < n_eng; k++)
            if (fabs(bot_wrap(brg[j] - brg[k])) >= BOT_SIT_CROSS) { cross = 1; break; }
    if (n_eng >= 2) s->sit_eng2 = (int)c->tick;
    if (s->intent == BOT_INT_RETREAT && s->sit_int != BOT_INT_RETREAT) {
        q->ret_n++;
        s->sit_ret_t0 = (int)c->tick;
        if (c->has_target && n_eng <= 1 && truth_hp(c, s->target) < 0.5 * myhp) q->ret_unn++;
    }
    s->sit_int = s->intent;
    if (!c->has_target || !c->t_seen) return;
    for (k = 0; k < BOT_WSLOTS; k++) {
        const bot_wslot *sl = &c->own->slot[k];
        if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || bot_slot_rounds(sl, c->m) <= 0) continue;
        if (c->m->wcaps[sl->weapon].usable && c->m->wcaps[sl->weapon].r_max > rmax) rmax = c->m->wcaps[sl->weapon].r_max;
    }
    for (j = 0; j < BOT_MAX_VT; j++) {
        const bot_vt *v = &c->w->vt[j];
        double d, h, t;
        if (!bot_enemy(c, j) || !((s->seen >> j) & 1u)) continue;
        d = dist2d(c->own->pos, v->pos);
        if (d > rmax) continue;
        n_in++;
        if ((c->w->valid & BOT_W_OWN_LOCKED_BY) && ((c->own->locked_by >> j) & 1u)) { lock_any = 1; if (j == s->target) lock_tgt = 1; }
        h = truth_hp(c, j);
        if (h < low_hp) { low_hp = h; low = j; }
        t = bot_enemy_dmg_u(c, j, d, c->speed, 0.0) * (truth_on_me(c, j) ? 1.0 : 0.3);
        if (t > top_thr) { top_thr = t; top = j; }
    }
    if (!n_in) return;
    q->tw_n++;
    q->cf_ticks += (uint32_t)cross;
    if (lock_any) { q->tw_lock[0]++; q->tw_lock[1] += (uint32_t)lock_tgt; }
    if (n_in >= 2) {
        q->tw_low[0]++;
        q->tw_low[1] += (uint32_t)(low == s->target);
        q->tw_thr[0]++;
        q->tw_thr[1] += (uint32_t)(top == s->target);
    }
}

/* Messung: eigener Tod - binnen BOT_SIT_RET_TICKS nach einem Rueckzug-Beginn (zu spaet/erfolglos) bzw. ohne Rueckzug, obwohl kurz vorher >= 2 Gegner
 * auf mir waren (zu spaet bzw. nie) */
void bot_sit_death(bot_ctx *c)
{
    bot_state *s = c->s;
    int recent = c->tick - s->sit_ret_t0 <= BOT_SIT_RET_TICKS && s->sit_ret_t0 >= s->life_t0;
    s->ctr.die_n++;
    if (recent) s->ctr.ret_die++;
    else if (c->tick - s->sit_eng2 <= BOT_SIT_ENG_TICKS) s->ctr.die_late++;
    s->sit_int = BOT_INT_IDLE;
}

/* ------------------------------------------------------------------ Bedrohungsbild (Verhalten, Profil w_sit) */

/* LP-Anteil eines Gegners, wie ihn ein Mensch sieht: grob in Vierteln (Schadensbild des VTs, wie bot_team hp_q / W690 weakness) */
static double vis_hp(const bot_ctx *c, int i)
{
    const bot_vt *v = &c->w->vt[i];
    if (!(c->w->valid & BOT_W_VT_HP) || v->hp_max <= 0.0) return 1.0;
    return bmax(0.25, -floor(-v->hp / v->hp_max * 4.0) / 4.0);
}

/* Arm von e zeigt auf den Punkt p (Toleranz wie bot_team binds) */
static int arm_on(const bot_ctx *c, int e, bot_vec3 p)
{
    const bot_vt *v = &c->w->vt[e];
    double d = dist2d(v->pos, p);
    return (c->w->valid & BOT_W_VT_AIM) && fabs(bot_wrap(bearing(v->pos, p) - v->aim_yaw)) < 0.08 + 6.0 / bmax(d, 10.0);
}

void bot_threat_update(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    const bot_world *w = c->w;
    bot_thr *t = &c->thr;
    double view = (w->valid & BOT_W_OWN_AIM) ? c->own->aim_yaw : c->own->hull_yaw, u = bot_area_use(p), hpf = 1.0, my_hp, reff = 0.0, ax = 0.0, az = 0.0;
    double brg[BOT_MAX_VT], order[BOT_MAX_VT], dm[BOT_MAX_VT], cum = 0.0, dmg = 0.0, vm_me = bmax(c->me->v_max, 1.0), wf = bot_flank_w(c);
    int i, j, k, n = 0, idx[BOT_MAX_VT], around, warn, warn_vis = 0;
    memset(t, 0, sizeof(*t));
    if (p->w_sit <= 0.0 || !(p->feat & BOT_F_SIT) || p->model < 1 || !(w->valid & BOT_W_VTS)) return;
    t->valid = 1;
    t->w = bclamp(p->w_sit, 0.0, 1.0);
    if ((w->valid & BOT_W_OWN_HP) && c->own->hp_max > 0.0) hpf = bclamp(c->own->hp / c->own->hp_max, 0.0, 1.0);
    my_hp = bmax(c->me->hp * hpf, 1.0);
    /* Wirkreichweite der eigenen Waffen (Anfahrt): beste Direktwaffe mit Munition */
    for (k = 0; k < BOT_WSLOTS; k++) {
        const bot_wslot *sl = &c->own->slot[k];
        const bot_weapon_caps *wc;
        if (sl->weapon == BOT_NONE || sl->weapon >= c->m->n_weapons || bot_slot_rounds(sl, c->m) <= 0) continue;
        wc = &c->m->wcaps[sl->weapon];
        if (wc->usable && wc->r_eff > reff) reff = wc->r_eff;
    }
    if (reff <= 0.0) reff = 300.0;
    /* W735-Wahrnehmung: Kegel der Stufe um die Arm-Gier, rundum waehrend der Treffer-Aufmerksamkeit; Warnton (Lock auf mich) nur mit BOT_F_EVWARN und ohne
     * Richtung - einem Gegner zugeordnet nur, wenn er im Blick ist und sein Arm auf mich zeigt */
    around = p->evade_view >= BOT_PI || (s->aw_until > (int)c->tick && (int)c->tick >= s->aw_from);
    warn = (p->feat & BOT_F_EVWARN) && (w->valid & BOT_W_OWN_LOCKED_BY) && c->own->locked_by;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v = &w->vt[i];
        if (!bot_enemy(c, i) || !(s->known & (1u << i))) continue;
        t->perc |= (uint16_t)(1u << i);
        if (((s->seen >> i) & 1u) && (around || bot_rel_angle(view, c->own->pos, v->pos) <= p->evade_view)) {
            t->vis |= (uint16_t)(1u << i);
            if (arm_on(c, i, c->own->pos) || (warn && ((c->own->locked_by >> i) & 1u) && bot_rel_angle(v->aim_yaw, v->pos, c->own->pos) < 0.35)) {
                t->on_me |= (uint16_t)(1u << i);
                if (warn && ((c->own->locked_by >> i) & 1u)) { warn_vis = 1; t->lock |= (uint16_t)(1u << i); }
            }
        }
    }
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v = &w->vt[i];
        const bot_vt_caps *vc;
        double d, wgt, hp_est, vx, out, dr, ally = 0.0;
        if (!((t->perc >> i) & 1u)) continue;
        vc = &c->m->vcaps[v->type];
        d = dist2d(c->own->pos, v->pos);
        /* Bedrohung fuer Verbuendete: im Blick, Arm auf einen Verbuendeten in seiner Reichweite (er bekaempft ihn gerade) */
        if ((t->vis >> i) & 1u)
            for (j = 0; j < BOT_MAX_VT; j++)
                if (j != s->platz && bot_ally(c, j) && dist2d(v->pos, w->vt[j].pos) < 1.1 * vc->prior_rmax && arm_on(c, i, w->vt[j].pos)) {
                    ally = vc->prior_dps;
                    break;
                }
        /* Anteil seines Feuers auf mir - nur aus dem, was ich von ihm wahrnehme */
        if ((t->on_me >> i) & 1u)                                     /* zielt auf mich; lockt er mich, trifft er besser (FSS, Lenkwaffe) */
            wgt = (warn && ((c->own->locked_by >> i) & 1u)) ? BOT_SIT_W_LOCK : 1.0;
        else if ((t->vis >> i) & 1u)                                  /* im Blick, Arm woanders: bekaempft einen Verbuendeten / erreicht mich mit dem Arm? */
            wgt = ally > 0.0 ? 0.1 : (fabs(bot_wrap(bearing(v->pos, c->own->pos) - v->hull_yaw)) <= vc->arm_range + 0.1 ? BOT_SIT_W_REACH : 0.15);
        else {                                                        /* nur Position (Radar/Team): Ausrichtung unbekannt, geteilt mit naeheren Verbuendeten */
            int nc = 0;
            for (j = 0; j < BOT_MAX_VT && nc < 3; j++)
                if (j != s->platz && bot_ally(c, j) && dist2d(v->pos, w->vt[j].pos) < d) nc++;
            wgt = ((warn && !warn_vis) ? 0.7 : 0.5) / (1.0 + nc);     /* Warnton ohne Schuetzen im Blick: einer davon lockt mich */
        }
        t->wgt[i] = wgt; /* W807: fuer die Stellungswahl (bot_pos_other) */
        t->dps[i] = bot_enemy_dmg_u(c, i, d, c->speed, u) * wgt * (((s->seen >> i) & 1u) ? 1.0 : 0.4); /* ohne Sichtlinie nur Steilfeuer/Umweg */
        /* meine Zeit bis zum Abschuss: Anfahrt auf Wirkreichweite, sichtbare LP / eigener Schaden dort (Verbuendete, die ihn sichtbar binden, helfen) */
        hp_est = vc->hp * vis_hp(c, i);
        vx = fabs(v->vel.x * bot_cos(bearing(c->own->pos, v->pos)) - v->vel.z * bot_sin(bearing(c->own->pos, v->pos)));
        dr = bmin(d, reff);
        out = bot_dmg_rate_u(c->m, c->me, c->own->slot, BOT_WSLOTS, vc, dr, vx, p->lead, 1, u);
        if (c->team.valid) { /* Verbuendete am Ziel: die ihn sichtbar binden bzw. beim Fokusziel des Teams der ganze Trupp (gleiche Rechnung, W691) */
            int ne = c->team.engaged[i];
            if (i == c->team.focus && c->team.n_ally - 1 > ne) ne = c->team.n_ally - 1;
            out *= 1.0 + 0.7 * c->team.w * (double)(ne > 3 ? 3 : ne);
        }
        t->ttk[i] = out > 1e-6 ? bmin(BOT_SIT_TTK_MAX, bmax(0.0, d - reff) / vm_me + hp_est / out) : BOT_SIT_TTK_MAX;
        if (t->ttk[i] < 0.5) t->ttk[i] = 0.5;
        t->val[i] = (t->dps[i] + 0.5 * ally + BOT_SIT_W_BASE * vc->prior_dps) / t->ttk[i];
        t->in += t->dps[i];
        if (t->dps[i] > 0.0) {
            double b = bearing(v->pos, c->own->pos);
            ax += t->dps[i] * bot_sin(b);
            az += t->dps[i] * bot_cos(b);
            /* Bedroher (Uebermacht, Kreuzfeuer) nur, wenn er mich erreicht: beobachtete Waffe (er hat geschossen) bis zu ihrer Reichweite, sonst die
             * Wirkreichweite des Typs (Vorannahme, Mittel der Hauptwaffen). Die Vorannahme der Hoechstreichweite (weitreichendste erlaubte Waffe)
             * loeste den Lage-Rueckzug schon 1,4 km vor dem Erstkontakt aus, ohne einen Treffer (Ersatzwelt S41: Erstkontakt 86 -> 155 s) */
            uint16_t ow = s->obs_weapon[i];
            double reach = (ow != BOT_NONE && ow < c->m->n_weapons) ? c->m->wcaps[ow].r_max : vc->prior_reff;
            if (wgt >= BOT_SIT_W_REACH && d <= reach) {
                brg[n] = bearing(c->own->pos, v->pos);
                idx[n++] = i;
                t->n_thr++;
            }
        }
    }
    for (i = 0; i < n && !t->cross; i++)
        for (j = i + 1; j < n; j++)
            if (fabs(bot_wrap(brg[i] - brg[j])) >= BOT_SIT_CROSS) { t->cross = 1; break; }
    {
        double l = bot_hypot2(ax, az);
        if (l > 1e-9) { t->ax = ax / l; t->az = az / l; }
    }
    /* Kampfbilanz: alle Gegner im Bild mit Bedrohung, nacheinander besiegt (Reihenfolge nach dps/ttk absteigend - die guenstigste Reihenfolge); jeder
     * schiesst, bis er faellt. Erwarteter Schaden / eigene LP: 1 = ausgeglichen (gleiche VTs, beide voll), 2 gegen 1 gleich = 3 */
    n = 0;
    /* Bewegungsvorteil wie in der Stellungswahl: kann ich den Gegner umkreisen (Kreisbahn 0,75 v_max auf dem engsten Band 0,35 r_eff schneller als seine Drehrate), wirkt
     * er im Mittel nur mit dem Totwinkel-Faktor (eingemischt mit dem Flanken-Gewicht) - sonst zoege sich ein schneller Spaeher vor jedem Schweren zurueck */
    for (i = 0; i < BOT_MAX_VT; i++)
        if (((t->perc >> i) & 1u) && t->dps[i] > 0.0) {
            const bot_vt *v = &w->vt[i];
            const bot_vt_caps *vc = &c->m->vcaps[v->type];
            double de = bmax(bmin(dist2d(c->own->pos, v->pos), 0.35 * reff), 50.0); /* engstes Band der Stellungswahl */
            double bf = bot_blind_factor(vc, BOT_PI, 0.75 * c->me->v_max / de, fabs(bot_wrap(bearing(v->pos, c->own->pos) - v->hull_yaw)));
            dm[n] = t->dps[i] * (1.0 - wf * (1.0 - bf));
            idx[n] = i;
            order[n] = dm[n] / t->ttk[i];
            n++;
        }
    for (i = 1; i < n; i++) { /* Einfuegesortierung, fest bei Gleichstand (Platz) */
        int xi = idx[i];
        double xo = order[i], xd = dm[i];
        for (j = i - 1; j >= 0 && order[j] < xo; j--) { idx[j + 1] = idx[j]; order[j + 1] = order[j]; dm[j + 1] = dm[j]; }
        idx[j + 1] = xi;
        order[j + 1] = xo;
        dm[j + 1] = xd;
    }
    for (i = 0; i < n; i++) {
        cum += t->ttk[idx[i]];
        dmg += dm[i] * cum;
    }
    t->m = dmg / my_hp;
    s->ctr.sit_n++;
}

/* Faktor auf die Zielbewertung (Abstandsmass, >= 1, 1 = bester Wert): Abstand zum besten Wert im Bild r = vmax / Wert (hoechstens BOT_SIT_PICK_MAX); nur
 * deutliche Unterschiede zaehlen (ueber BOT_SIT_PICK_DEAD, sonst entscheiden Abstand, Lock-Kandidat, Fokus und Flaeche wie bisher), gemischt nach w_sit -
 * 1 + w (r - Totzone): Godlike voll, Ass fast, Veteran halb; ohne Transzendente (Regeln §1) */
double bot_threat_pick(const bot_ctx *c, int i, double vmax)
{
    const bot_thr *t = &c->thr;
    double r;
    if (!t->valid || !((t->perc >> i) & 1u) || vmax <= 0.0) return 1.0;
    r = bclamp(vmax / bmax(t->val[i], 1e-9), 1.0, BOT_SIT_PICK_MAX);
    return r <= BOT_SIT_PICK_DEAD ? 1.0 : 1.0 + t->w * (r - BOT_SIT_PICK_DEAD);
}

/* Rueckzug nach Lage (Profil w_sit): verloren ab Kampfbilanz BOT_SIT_LOST + BOT_SIT_LOST_W x (1 - w) (Godlike 1,5, Ass 1,8, Veteran 2,5 - 2 gleiche gegen
 * einen = 3, auch bei vollen LP), gewonnen unter BOT_SIT_HOLD x w (Godlike 0,7, Ass 0,6, Veteran 0,35): dann haelt der Bot den LP-Rueckzug zurueck (Gegner
 * schwaecher, Abschluss naeher als der eigene Tod). Ein ATTACK-Befehl (W731) hat Vorrang vor dem Lage-Rueckzug (der LP-Rueckzug bleibt). */
int bot_threat_retreat(bot_ctx *c, int lp_retreat, int under_fire)
{
    const bot_thr *t = &c->thr;
    bot_state *s = c->s;
    double lost;
    if (!t->valid) return 0;
    lost = BOT_SIT_LOST + BOT_SIT_LOST_W * (1.0 - t->w);
    s->sit_m = t->m;
    if (lp_retreat) {
        s->sit_lage = 0;
        /* nur, wenn ich weiss, wer mich bekaempft (mindestens ein Bedroher im Bild) - Treffer von Unbekannten (Steilfeuer, ausserhalb des Blicks)
         * erklaeren keine gewonnene Lage */
        if (t->n_thr >= 1 && t->m < BOT_SIT_HOLD * t->w) { s->ctr.sit_hold++; return -1; }
        return 0;
    }
    /* laufender Lage-Rueckzug endet, sobald die Lage wieder offen ist (Verbuendete da, Gegner weg/abgelenkt) - nicht starr 15 s */
    if (s->sit_lage && c->tick < s->retreat_until && t->m < BOT_SIT_END * lost) { s->sit_lage = 0; return -2; }
    /* nur bei Uebermacht (mindestens zwei Gegner bedrohen mich): allein gegen einen kommen LP nicht wieder, Abwenden schenkt ihm freie Treffer - dort
     * bleibt der LP-Rueckzug (Ersatzwelt S45: mit Lage-Rueckzug auch 1 gegen 1 verlor Godlike gegen das Ass 5:7) */
    if (!under_fire || t->n_thr < 2 || t->m <= lost) return 0;
    if (s->ord_leader >= 0 && s->ord == BOT_ORD_ATTACK) return 0;
    s->sit_lage = 1;
    s->ctr.sit_lost++;
    return 1;
}

/* Gegner im Bild mit Bedrohung (ausser skip), die den Punkt q (Boden) in ihrer Reichweite sehen (ihr Auge, mein Zielknoten) - Rueckzugsweg aus ihrer Sicht */
int bot_threat_seen_by(const bot_ctx *c, bot_vec3 q, int skip)
{
    int k, n = 0;
    for (k = 0; k < BOT_MAX_VT; k++) {
        const bot_vt *vk = &c->w->vt[k];
        const bot_vt_caps *kc;
        if (k == skip || !((c->thr.perc >> k) & 1u) || c->thr.dps[k] <= 0.0) continue;
        kc = &c->m->vcaps[vk->type];
        if (dist2d(vk->pos, q) < 1.05 * kc->prior_rmax && bot_los(c->m, vk->pos, kc->eye_h, q, c->me->aim_h)) n++;
    }
    return n;
}
