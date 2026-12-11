/* bot_position.c - W807 BOT-POSITION: Stellung im Gefecht (LOC_BOT_AI §38).
 *
 * Messung gegen die Wahrheit des Weltbilds (bot_pos_count): nur Zaehler, keine Entscheidung. Wer mich sieht, wer mich erreicht, wohin ein Gegner
 * zielt, ist hier exakt - die Entscheidungen sehen davon nur, was die Stufe wahrnimmt (bot_threat.c, Team-Weltbild).
 */
#include "bot_internal.h"

#define POS_TT 10        /* Taktik-Takt (Ticks, wie TACTIC_TICKS in bot_tactic.c) */
#define POS_SHIFT_M 60.0 /* Stellungswechsel: das Stellungsziel springt weiter als das */
#define POS_HI_M 5.0     /* "Hoehe": eigener Boden so viel ueber dem des Ziels */

/* Wahrheit: Gegner j erreicht mich mit seiner Waffe (beobachtet bzw. Typ) */
static int truth_reach(const bot_ctx *c, int j)
{
    const bot_vt *v = &c->w->vt[j];
    double r = c->m->vcaps[v->type].prior_rmax;
    uint16_t ow = c->s->obs_weapon[j];
    if (ow != BOT_NONE && ow < c->m->n_weapons) r = bmax(r, c->m->wcaps[ow].r_max);
    return dist2d(v->pos, c->own->pos) <= r;
}

/* Wahrheit: Gegner j sieht mich (sein Augenknoten, mein Zielknoten) */
static int truth_sees(const bot_ctx *c, int j)
{
    const bot_vt *v = &c->w->vt[j];
    return bot_los(c->m, v->pos, c->m->vcaps[v->type].eye_h, c->own->pos, c->me->aim_h);
}

/* Wahrheit: der Arm von Gegner j zeigt auf einen meiner Verbuendeten in seiner Reichweite (Ziel gebunden) */
static int truth_bound(const bot_ctx *c, int j)
{
    const bot_vt *v = &c->w->vt[j];
    double r = c->m->vcaps[v->type].prior_rmax;
    int k;
    if (!(c->w->valid & BOT_W_VT_AIM)) return 0;
    for (k = 0; k < BOT_MAX_VT; k++) {
        double d;
        if (!bot_ally(c, k)) continue;
        d = dist2d(v->pos, c->w->vt[k].pos);
        if (d <= r && fabs(bot_wrap(bearing(v->pos, c->w->vt[k].pos) - v->aim_yaw)) < 0.08 + 6.0 / bmax(d, 10.0)) return 1;
    }
    return 0;
}

double bot_pos_ground(const bot_ctx *c, bot_vec3 p)
{
    return (c->m->valid & BOT_M_HEIGHT) ? bot_ground(c->m, p.x, p.z) : p.y;
}

/* Messung je Taktik-Takt (nach der Entscheidung, Absicht und Stellungsziel stehen): im Gefecht = Ziel sichtbar, mindestens ein Gegner erreicht mich
 * oder ich ihn mit einer Direktwaffe */
void bot_pos_count(bot_ctx *c)
{
    bot_state *s = c->s;
    bot_counters *q = &s->ctr;
    double rx = bot_direct_rmax(c), dh;
    int j, n_reach = 0, n_seen = 0, tgt_sees = 0, hid_other = 0;
    if (!c->has_target || !c->t_seen || s->target < 0) return;
    for (j = 0; j < BOT_MAX_VT; j++) {
        int r, v;
        if (!bot_enemy(c, j)) continue;
        r = truth_reach(c, j);
        if (!r) continue;
        v = truth_sees(c, j);
        n_reach++;
        n_seen += v;
        if (j == s->target) tgt_sees = v;
        else if (!v) hid_other = 1;
    }
    if (!n_reach && c->tdist > rx) { s->pq_t = 0; return; }
    q->pq_n++;
    q->pq_seen += (uint32_t)n_seen;
    q->pq_open2 += n_seen >= 2 ? 1u : 0u;
    if (n_reach >= 2) {
        q->pq_two++;
        q->pq_cov2 += (tgt_sees && hid_other) ? 1u : 0u;
    }
    dh = bot_pos_ground(c, c->own->pos) - bot_pos_ground(c, c->tpos);
    q->pq_dh += (int32_t)floor(dh + 0.5);
    q->pq_hi += dh >= POS_HI_M ? 1u : 0u;
    q->pq_dist += (uint32_t)(c->tdist + 0.5);
    q->pq_at += ((s->intent == BOT_INT_ATTACK || s->intent == BOT_INT_FLANK) && dist2d(c->own->pos, s->goal) <= POS_SHIFT_M) ? 1u : 0u; /* W809 */
    if (s->intent == BOT_INT_FLANK) {
        q->pq_flank++;
        q->pq_flankb += truth_bound(c, s->target) ? 1u : 0u;
    }
    if (s->pq_t > 0 && c->tick - s->pq_t <= 2 * POS_TT) {
        q->pq_mv += (uint32_t)(bot_hypot2(c->own->pos.x - s->pq_x, c->own->pos.z - s->pq_z) + 0.5);
        if (bot_hypot2(s->goal.x - s->pq_gx, s->goal.z - s->pq_gz) > POS_SHIFT_M) {
            q->pq_shift++;
            if (s->target != s->pq_tgt) q->pq_sh_tgt++;
            else if (s->intent != s->pq_int) q->pq_sh_int++;
            else if (s->ep_t == (int)c->tick && s->ep_cause > 0) { /* W809: Ursache aus der Stellungswahl */
                q->pq_sc[s->ep_cause - 1]++;
                q->pq_hm[s->ep_hm]++;
                q->pq_lat += s->ep_lat ? 1u : 0u;
                q->pq_hd[s->ep_hd]++;
            }
        }
    }
    { /* Entfernungswahl: eigene Wirkung je Ziel-LP minus seine je eigene LP (Weltbild der Stufe) hier, 100 m naeher, 100 m weiter */
        bot_wslot rs[BOT_WSLOTS];
        double best = -1e18, val[3], dd[3] = {c->tdist, c->tdist - 100.0, c->tdist + 100.0};
        int k, bi = 0;
        bot_ready_slots(c, rs);
        for (k = 0; k < 3; k++) {
            double d = bmax(dd[k], 30.0);
            val[k] = bot_dmg_rate(c->m, c->me, rs, BOT_WSLOTS, c->tcaps, d, 5.0, s->prof.lead, 1) / bmax(c->t_hp_est, 1.0) -
                     bot_enemy_dmg_u(c, s->target, d, 5.0, 0.0) / bmax(c->me->hp, 1.0);
            if (val[k] > best + 1e-9) { best = val[k]; bi = k; }
        }
        q->pq_rng[bi == 0 ? 2 : bi == 1 ? 0 : 1]++;
    }
    s->pq_t = (int)c->tick;
    s->pq_x = c->own->pos.x;
    s->pq_z = c->own->pos.z;
    s->pq_gx = s->goal.x;
    s->pq_gz = s->goal.z;
    s->pq_tgt = s->target;
    s->pq_int = s->intent;
}

/* ------------------------------------------------------------------ Verhalten (Profil w_pos, Merkmale BOT_F_*) */

/* B1 Flanke nur gegen ein gebundenes Ziel (BOT_F_FLANKBIND): bindet ein Verbuendeter das Ziel (Team-Lagebild W691: einer von uns zielt auf es oder es zielt
 * auf einen von uns, pair), bleibt die Flanke wie bisher (dort verstaerkt sie schon W691). Allein am Ziel zaehlt der Totwinkel weniger: zielt das Ziel
 * (wahrgenommen: im Blick, Arm auf mich, bzw. es schiesst auf mich) auf mich, faehrt ein Spieler nicht vor seinem Rohr um es herum, sondern kaempft aus
 * der Stellung mit dem besten Austausch (x (1 - 0,8 w_pos)); sonst x (1 - 0,4 w_pos). */
double bot_pos_flank_mul(const bot_ctx *c, int e, int pair)
{
    const bot_profile *p = &c->s->prof;
    double w = bclamp(p->w_pos, 0.0, 1.0);
    int aims;
    if (!(p->feat & BOT_F_FLANKBIND) || w <= 0.0 || p->model < 1 || e < 0 || pair) return 1.0;
    aims = c->t_firing_at_me || (c->thr.valid && ((c->thr.on_me >> e) & 1u));
    return 1.0 - (aims ? 0.8 : 0.4) * w;
}

/* W809 Stellung halten (BOT_F_POSKEEP, Profil w_hold; LOC_BOT_AI §40, vorher W807 B3 mit w_pos). Die Stellungswahl legt je Taktik-Takt (1/3 s) ein Raster
 * aus Baendern x Winkeln um das Ziel und nahm den besten Punkt. Messung W809 (LOCBOT: Position ursache=): von den Wechseln > 60 m bei gleichem Ziel und
 * gleicher Absicht kommt der groesste Teil daher, dass die Baender selbst wechseln - die Wirkreichweite der feuerbereiten Waffen (W717 bot_ready_slots:
 * Lenkwaffe ohne Lock, Munitionsdisziplin, Lock-Wartezeit) flackert zwischen den Waffen, die Anfahrt (1,3 x Reichweite) schaltet an und aus -, dazu wandert
 * der Mittelpunkt mit dem Ziel; die Bewertung des bisherigen Punkts lag dabei meist nur wenige Prozent unter dem neuen besten. Ein Spieler waehlt eine
 * Stellung und faehrt hin, solange sie gut bleibt: das bisherige Stellungsziel (hp: gleiche Weltrichtung und gleicher Abstand vom Mittelpunkt wie beim
 * letzten Takt - es faehrt mit dem Ziel mit, dreht aber nicht mit seinem Rumpf; ein fester Weltpunkt blieb hinter einem davonfahrenden Ziel zurueck, S74B)
 * wird in jedem Takt wie jeder Rasterpunkt bewertet - mit denselben Eingaben, nichts ist eingefroren - und ein anderer Punkt gewinnt erst mit Vorsprung (Wechselschwelle
 * BOT_HOLD_MARGIN x w_hold vom groesseren Betrag). Wird die Stellung schlecht (Sicht weg, Ziel faehrt davon, zweiter Gegner), faellt ihr Wert und der
 * Wechsel kommt sofort. Die Schwelle gilt nur auf dem Weg: angekommen (<= BOT_HOLD_R, dort Gefechtsbewegung) bzw. nach BOT_HOLD_T waehlt der Bot wieder
 * frei (nur die alte Hysterese von 8 %) - eine feste Schwelle auch an der Stellung hielt ihn in der Ersatzwelt dort fest, wo schrittweises Nachruecken
 * (476 -> 368 -> 272 m, S74A) mehr Wirkung brachte. Weitere Bedingungen: das bisherige Ziel stammt aus der Stellungswahl des letzten Takts gegen dasselbe
 * Ziel (had), und es liegt hoechstens 1,3 x weitestes Band bzw. Reichweite vom Ziel entfernt. */
int bot_pos_keep_ok(const bot_ctx *c, bot_vec3 tc, bot_vec3 hp, const double *bands, int nb, double rready, int had)
{
    const bot_state *s = c->s;
    const bot_profile *p = &s->prof;
    double dmax = rready;
    int b;
    if (!(p->feat & BOT_F_POSKEEP) || p->w_hold <= 0.0 || p->model < 1 || !had) return 0;
    if (dist2d(c->own->pos, hp) <= BOT_HOLD_R || c->tick - s->ep_g0 >= BOT_HOLD_T) return 0; /* angekommen bzw. Haltezeit um: freie Wahl */
    for (b = 0; b < nb; b++) dmax = bmax(dmax, bands[b]);
    return dist2d(tc, hp) <= 1.3 * dmax;
}

/* Hysterese der Umschalter in der Stellungswahl (Abfangpunkt statt Ziel ab 2,5 x r_eff, Anfahrt ab 1,3 x Reichweite): Messung W809 - die Bots kaempfen um
 * 1000 m, genau an der Anfahrt-Schwelle; das Umschalten zwischen dem Anfahrt-Raster (5 Winkel um meine Peilung) und dem vollen Raster um das Ziel war die
 * groesste einzelne Ursache der Stellungswechsel. War der Umschalter im letzten Takt an (was), gilt die Schwelle x (1 - BOT_HOLD_HYST x w_hold). */
double bot_pos_hyst(const bot_ctx *c, int was)
{
    const bot_profile *p = &c->s->prof;
    if (!was || !(p->feat & BOT_F_POSHYST) || p->w_hold <= 0.0 || p->model < 1) return 1.0;
    return 1.0 - BOT_HOLD_HYST * bclamp(p->w_hold, 0.0, 1.0);
}

/* Haltevorteil (additiv): Anteil BOT_HOLD_MARGIN x w_hold am groesseren Betrag von bisheriger Stellung und bestem Rasterpunkt - relativ allein zum
 * eigenen Wert waere die Schwelle bei Werten um 0 (Austausch ausgeglichen) wirkungslos */
double bot_pos_keep_bonus(const bot_ctx *c, double sc, double best_grid)
{
    double ref = best_grid > -1e17 ? bmax(fabs(sc), fabs(best_grid)) : fabs(sc);
    return BOT_HOLD_MARGIN * bclamp(c->s->prof.w_hold, 0.0, 1.0) * ref;
}

/* B2 Sichtlinie zum zweiten Bedroher (BOT_F_LOS2): weitere bekannte Gegner zaehlen in der Stellungswahl mit dem Anteil ihres Feuers auf mir, den die
 * Stufe wahrnimmt (Bedrohungsbild W804: zielt/lockt mich 1/1,2, im Blick mit dem Arm auf einem Verbuendeten 0,1, nur Position 0,5 geteilt durch naehere
 * Verbuendete) statt pauschal 0,6, und eine Stellung, die er nicht sieht (sein Augenknoten -> mein Zielknoten), x (1 - 0,9 w_pos). Allein am Ziel (bindet
 * ein Partner das Ziel, hat die Kreuzfeuer-Stellung Vorrang, W723); ohne Ass-Lagebild (Veteran) zaehlen weitere Gegner nur grob (x w_pos). */
double bot_pos_los2_w(const bot_ctx *c, int pair)
{
    const bot_profile *p = &c->s->prof;
    if (!(p->feat & BOT_F_LOS2) || p->w_pos <= 0.0 || p->model < 1 || !c->thr.valid || pair) return 0.0;
    return bclamp(p->w_pos, 0.0, 1.0);
}

double bot_pos_other(const bot_ctx *c, int k, bot_vec3 cg, double w2, int *hid)
{
    const bot_vt *vk = &c->w->vt[k];
    double f = bclamp(c->thr.wgt[k], 0.0, 1.2) * ((c->s->prof.model >= 2 && (c->s->prof.feat & BOT_F_ACETAC)) ? 1.0 : w2); /* Ass-Lagebild wie ACETAC in bot_tactic.c */
    if (f > 0.0 && !bot_los(c->m, vk->pos, c->m->vcaps[vk->type].eye_h, cg, c->me->aim_h)) {
        f *= 1.0 - 0.9 * w2;
        (*hid)++;
    }
    return f;
}

/* B4 Raster in Weltrichtung (BOT_F_POSGRID): die 12 Winkel der Stellungswahl lagen fest zur Rumpfgier des Ziels (phi = -pi, -5pi/6, ...). Mit dem Raster an
 * meiner eigenen Peilung vom Ziel (phi_me + k pi/6) liegt ein Kandidat immer auf meiner Linie und die uebrigen drehen nur, wenn ich das Ziel umfahre - nicht,
 * wenn das Ziel seinen Rumpf dreht. Die Bewertung (Totwinkel aus dem Winkel zur Nase des Ziels) bleibt gleich. Ein Schalter, keine Abstufung. */
double bot_pos_grid0(const bot_ctx *c, double phi_me)
{
    const bot_profile *p = &c->s->prof;
    if (!(p->feat & BOT_F_POSGRID) || p->w_pos <= 0.0 || p->model < 1) return 0.0;
    return phi_me;
}
