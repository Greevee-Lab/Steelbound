/* bot_caps.c - W661 BOT-AI: Faehigkeitswerte je Waffe und VT (LOC_BOTS_VERHALTEN.md §2.1/§3.1), Trefferchance,
 * Flugbahn. Klassen nur ueber const-Schwellen als Hinweis (nie VT-Namen oder Waffen-IDs). */
#include "bot_internal.h"

double bot_t_flight(const bot_weapon_caps *wc, double d)
{
    double t;
    if (wc->v_proj <= 1.0) return 0.0;
    t = d / (wc->guided ? wc->v_proj * BOT_GUIDED_SPEEDUP : wc->v_proj); /* Raketen beschleunigen */
    if (wc->indirect && wc->gravity > 0.1) {
        double p;
        if (bot_ballistic_pitch(wc->v_proj, wc->gravity, d, 0.0, 1, &p) &&
            (p <= wc->max_pitch || bot_ballistic_pitch(wc->v_proj, wc->gravity, d, 0.0, 0, &p))) {
            double cp = bot_cos(p);
            if (cp > 0.05) t = d / (wc->v_proj * cp);
        }
    }
    return t;
}

/* Elevation fuer Distanz d und Hoehenunterschied h (Ziel - Waffe); high = Steilfeuer. 1 = loesbar. */
int bot_ballistic_pitch(double v, double g, double d, double h, int high, double *pitch)
{
    double v2 = v * v, disc;
    if (d < 1.0) d = 1.0;
    if (g < 1e-6) { *pitch = bot_atan2(h, d); return 1; }
    disc = v2 * v2 - g * (g * d * d + 2.0 * h * v2);
    if (disc < 0.0) { *pitch = BOT_PI / 4.0; return 0; }
    disc = sqrt(disc);
    *pitch = bot_atan((v2 + (high ? disc : -disc)) / (g * d));
    return 1;
}

/* Trefferchance einer Waffe auf ein Ziel mit Trefferradius hit_r (Konzept §3.1 Feuerdisziplin):
 * Streuung x Distanz, Flugzeit x Quergeschwindigkeit (Rest nach Vorhalt) + Ausweichraum, eigene Zielabweichung,
 * Abwertung ueber 70 % der Maximalreichweite. */
double bot_p_hit(const bot_weapon_caps *wc, double d, double v_cross, double lead, double aim_err, double v_self,
                 double hit_r)
{
    double t, sig_s, sig_m, p;
    if (!wc->usable || d > wc->r_max || d < wc->r_min) return 0.0;
    t = bot_t_flight(wc, d);
    if (wc->guided) {
        p = 0.85 - 0.25 * bclamp(v_cross / 25.0, 0.0, 1.0);
    } else if (wc->melee) {
        p = 0.9;
    } else {
        double r = hit_r;
        if (wc->area) r += wc->area_radius * 0.7;
        sig_s = d * wc->spread + d * aim_err + v_self * 0.01 * d / 50.0 + 0.5;
        /* Ausweichraum: ein stehendes Ziel weicht kaum aus (Anteil waechst mit der Quergeschwindigkeit) */
        sig_m = v_cross * t * (1.0 - bclamp(lead, 0.0, 1.0)) + 0.5 * BOT_JINK_ACC * t * t * bclamp(0.15 + v_cross / 8.0, 0.0, 1.0);
        p = bmin(1.0, r / sig_s) * bmin(1.0, r / bmax(sig_m, 1e-3));
    }
    /* W668: Abwertung erst ab 85 % der Reichweite (vorher 70 %; Lauf B0M2: 200-400 m 40 % Treffer, Modell sagte deutlich weniger) */
    if (d > 0.85 * wc->r_max && wc->r_max > 1.0) p *= 1.0 - 0.8 * (d - 0.85 * wc->r_max) / (0.15 * wc->r_max);
    return bclamp(p, 0.0, 1.0);
}

static int weapon_class(const bot_weapon_data *wd, const bot_weapon_caps *wc)
{
    if (wd->is_sub == 2) return BOT_WC_CHAFF;
    if (wd->damage <= 1.0) return BOT_WC_MARKER;
    if (wc->melee) return BOT_WC_MELEE;
    if (wc->needs_still) return BOT_WC_GAUSS;
    if (wc->indirect) return BOT_WC_ARTY;
    if (wc->guided) return BOT_WC_GUIDED;
    if (wd->r_max <= BOT_T_FLAME_R && wd->shots_per_burst >= 2) return BOT_WC_FLAME;
    if (wd->r_max <= 40.0) return BOT_WC_MINE;
    if (wd->proj_per_shot >= BOT_T_MLR_PROJ) return BOT_WC_MLR;
    if (wd->proj_per_shot >= BOT_T_SALVO_PROJ) return BOT_WC_SALVO;
    if (wd->is_sub && wd->v_proj >= BOT_T_RAIL_V) return BOT_WC_RAIL;
    if (!wd->is_sub && wd->v_proj >= BOT_T_SNIPER_V) return BOT_WC_SNIPER;
    if (wd->shots_per_burst >= BOT_T_MG_BURST) return BOT_WC_MG;
    if (wd->is_sub && wd->r_max <= BOT_T_MELEE_R) return BOT_WC_GRENADE;
    if (wd->shots_per_burst >= BOT_T_ASSAULT_BURST) return BOT_WC_ASSAULT;
    return BOT_WC_CANNON;
}

static void weapon_caps(const bot_weapon_data *wd, bot_weapon_caps *wc, double max_pitch)
{
    int spb = (wd->valid & BOT_WD_BURST) ? (wd->shots_per_burst > 0 ? wd->shots_per_burst : 1) : 1;
    int bt = (wd->valid & BOT_WD_BURST) ? wd->burst_ticks : 0;
    int pt = (wd->valid & BOT_WD_BURST) ? wd->pause_ticks : 60;
    int pps = (wd->valid & BOT_WD_PROJ) ? (wd->proj_per_shot > 0 ? wd->proj_per_shot : 1) : 1;
    double d;
    memset(wc, 0, sizeof(*wc));
    wc->r_min = wd->r_min;
    wc->r_max = wd->r_max;
    wc->v_proj = wd->v_proj;
    wc->spread = ((wd->valid & BOT_WD_SPREAD) ? wd->spread_deg : 2.0) * (BOT_PI / 180.0);
    wc->gravity = (wd->valid & BOT_WD_GRAVITY) ? wd->gravity : 0.0;
    wc->cycle_s = (double)((spb - 1) * bt + (pt > 0 ? pt : 1)) * BOT_TICK_S;
    wc->dmg_per_round = wd->damage * (double)pps;
    wc->burst_dmg = wc->dmg_per_round * (double)spb;
    wc->dps = wc->burst_dmg / bmax(wc->cycle_s, BOT_TICK_S);
    wc->ammo_total = (double)wd->mag * (double)(wd->mags > 0 ? wd->mags : 1);
    wc->max_pitch = max_pitch;
    /* Flags: Datenfeld mit valid-Bit, sonst aus Schwellen abgeleitet */
    wc->indirect = (wd->valid & BOT_WD_INDIRECT) ? wd->indirect : (wc->gravity >= BOT_T_ARTY_G && wd->r_min > 0.0);
    wc->guided = (wd->valid & BOT_WD_GUIDED) ? wd->guided : 0;
    wc->needs_scope = (wd->valid & BOT_WD_SCOPE) ? wd->needs_scope : (!wd->is_sub && wd->v_proj >= BOT_T_SNIPER_V);
    wc->needs_still = (wd->valid & BOT_WD_STILL) ? wd->needs_still : 0;
    wc->melee = (wd->valid & BOT_WD_MELEE) ? wd->melee : (wd->is_sub == 1 && wd->v_proj <= 0.0);
    wc->area = (wd->valid & BOT_WD_AREA) ? wd->area : (wc->indirect || pps >= BOT_T_MLR_PROJ);
    wc->area_radius = wc->area ? ((wd->valid & BOT_WD_AREA) && wd->area_radius > 0.0 ? wd->area_radius : 15.0) : 0.0;
    wc->energy_req = (wd->valid & BOT_WD_ENERGY) ? wd->energy_req : ((wc->melee || wc->needs_still) ? 1.0 : 0.0);
    wc->usable = (wd->is_sub != 2) && wd->damage > 1.0 && wd->r_max > 0.0 && (wc->melee || wd->v_proj > 0.0);
    wc->cls = weapon_class(wd, wc);
    /* r_eff: groesste Distanz mit p_hit >= 50 % auf ein bewegtes Referenzziel (halber Vorhalt) */
    wc->r_eff = wc->r_min;
    for (d = wc->r_min + 10.0; d <= wc->r_max; d += 10.0) {
        if (bot_p_hit(wc, d, BOT_REF_CROSS, 0.5, 0.0, 0.0, BOT_HIT_R) >= 0.5) wc->r_eff = d;
    }
    if (wc->indirect || wc->guided) wc->r_eff = bmax(wc->r_eff, 0.8 * wc->r_max);
    if (wc->melee) wc->r_eff = wc->r_max;
    /* Kosten eines Schusses: Schaden je Patrone gegen Vorrat (wenige, starke Schuesse sind teuer) */
    wc->cost = bclamp(wc->dmg_per_round / (wc->dmg_per_round + 500.0) + (wc->ammo_total <= 16.0 ? 0.3 : 0.0)
                      + (wc->guided ? 0.2 : 0.0) + (wc->needs_still ? 0.2 : 0.0), 0.0, 1.0);
}

static int archetype(const bot_vt_caps *vc, double best_rmax, int has_sniper, int has_arty, int has_melee)
{
    switch (vc->role) { /* Rolle hat Vorrang (Datenblatt Kap. 5), Bewaffnung kann verschieben */
    case 8: return BOT_AT_SCOUT;
    case 9: return BOT_AT_SNIPER;
    case 7: return BOT_AT_LIGHT;
    case 5: return BOT_AT_SUPPORT;
    case 0: return (vc->v_max >= BOT_T_VFAST_V - 2.0) ? BOT_AT_ASSAULT : BOT_AT_FORTRESS;
    case 2: case 3: return BOT_AT_ASSAULT;
    case 1: return BOT_AT_MELEE;
    case 6: return BOT_AT_BASIC;
    case 4: return vc->gen <= 1 ? BOT_AT_BASIC : BOT_AT_MEDIUM;
    default: break;
    }
    (void)best_rmax;
    if (has_sniper) return BOT_AT_SNIPER;
    if (has_arty) return BOT_AT_SUPPORT;
    if (has_melee) return BOT_AT_MELEE;
    if (vc->v_max >= BOT_T_VFAST_V && vc->hp <= 2000.0) return BOT_AT_SCOUT;
    if (vc->v_max >= BOT_T_FAST_V && vc->hp < BOT_T_LIGHT_HP) return BOT_AT_LIGHT;
    if (vc->v_max >= 22.0 && vc->hp >= BOT_T_ROBUST_HP) return BOT_AT_ASSAULT;
    if (vc->hp >= 8000.0) return BOT_AT_FORTRESS;
    if (vc->hp >= 2800.0) return BOT_AT_MEDIUM;
    return BOT_AT_BASIC;
}

static const double cls_climb_tab[BOT_NAV_CLASSES] = { 0.30, 0.48, 0.60, 0.75 }; /* W663: 0,48 = LoC gemessen (alle VTs) */

void bot_caps_compute(bot_map *m)
{
    int i, k;
    for (i = 0; i < BOT_NAV_CLASSES; i++) {
        m->cls_climb[i] = cls_climb_tab[i];
        m->cls_ford[i] = m->ford_in > 0.0 ? m->ford_in : BOT_FORD_DEFAULT;
    }
    for (i = 0; i < m->n_weapons && i < BOT_MAX_WEAPONS; i++) weapon_caps(&m->weapon[i], &m->wcaps[i], fabs(m->vm.aim_y_per_unit) * m->vm.lever_max); /* W717: Vorzeichen = Hebelrichtung */
    for (i = 0; i < m->n_vts && i < BOT_MAX_VT_TYPES; i++) {
        const bot_vt_data *vd = &m->vt[i];
        bot_vt_caps *vc = &m->vcaps[i];
        double sum_dps = 0.0, sum_reff = 0.0, rmax = 0.0, best_rmax = 0.0;
        int n = 0, sn = 0, ar = 0, me = 0;
        memset(vc, 0, sizeof(*vc));
        vc->v_max = vd->v_max > 0.5 ? vd->v_max : 15.0;
        vc->hp = vd->hp > 1.0 ? vd->hp : 2000.0;
        vc->turn_rate = vd->turn_rate > 1e-3 ? vd->turn_rate : 0.2;
        vc->role = (vd->valid & BOT_VD_ROLE) ? vd->role : -1;
        vc->accel = (vd->valid & BOT_VD_ACCEL) && vd->accel > 0.0 ? vd->accel : vc->v_max / 4.0;
        vc->arm_range = (vd->valid & BOT_VD_ARM) ? vd->arm_range : 2.0;
        vc->arm_rate = (vd->valid & BOT_VD_ARM) ? vd->arm_rate : 1.2;
        vc->climb = m->climb_in > 0.0 ? m->climb_in : (vd->valid & BOT_VD_CLIMB) ? vd->climb : bclamp(0.25 + vc->accel * 0.04, 0.25, 0.75);
        vc->ford = m->ford_in > 0.0 ? m->ford_in : (vd->valid & BOT_VD_FORD) ? vd->ford_depth : BOT_FORD_DEFAULT;
        vc->dodge_cost = (vd->valid & BOT_VD_DODGE) ? vd->dodge_cost : 0.15;
        vc->gen = (vd->valid & BOT_VD_GEN) ? vd->gen : 1;
        vc->radius = (vd->valid & BOT_VD_RADIUS) && vd->radius > 0.5 ? vd->radius : BOT_HIT_R;
        vc->lock_r = (vd->valid & BOT_VD_LOCKR) && vd->lock_r > 0.5 ? vd->lock_r : 0.0; /* W717 */
        vc->half_w = (vd->valid & BOT_VD_HALFW) && vd->half_w > 0.5 ? vd->half_w : bmin(vc->radius, 4.5); /* W698 */
        if ((vd->valid & BOT_VD_GEO) && vd->eye_h > 1.0 && vd->aim_h > 0.5) { /* W719 */
            vc->eye_h = vd->eye_h;
            vc->aim_h = vd->aim_h;
            vc->muzzle_h[0] = vd->muzzle_h[0] > 1.0 ? vd->muzzle_h[0] : vd->eye_h;
            vc->muzzle_h[1] = vd->muzzle_h[1] > 1.0 ? vd->muzzle_h[1] : vc->muzzle_h[0];
        } else {
            vc->eye_h = vc->muzzle_h[0] = vc->muzzle_h[1] = m->vm.weapon_height;
            vc->aim_h = m->vm.target_height;
        }
        /* Nachfuehrrate: Rumpf + Arm; toter Winkel = Bereich hinter der Armreichweite */
        vc->track_rate = vc->turn_rate + (vc->arm_range > 0.3 ? vc->arm_rate * 0.5 : 0.0);
        vc->blind_half = bclamp(BOT_PI - vc->arm_range, 0.0, BOT_PI);
        vc->mclass = 0; /* nach der Schleife (Klassen aus den Daten) */
        for (k = 0; k < m->n_weapons && k < 64; k++) {
            const bot_weapon_caps *wc = &m->wcaps[k];
            if (!(vd->valid & BOT_VD_ALLOWED) || !((vd->allowed >> k) & 1u) || !wc->usable) continue;
            if (m->weapon[k].is_sub == 0) { sum_dps += wc->dps; sum_reff += wc->r_eff; n++; }
            if (wc->r_max > rmax) rmax = wc->r_max;
            if (wc->cls == BOT_WC_SNIPER) sn = 1;
            if (wc->indirect) ar = 1;
            if (wc->melee || wc->cls == BOT_WC_FLAME) me = 1;
            if (wc->r_eff > best_rmax) best_rmax = wc->r_eff;
        }
        /* Vorannahme ueber die Waffen dieses Typs (Fairness §6): Mittel der erlaubten Hauptwaffen */
        vc->prior_dps = n ? sum_dps / n : 150.0;
        vc->prior_reff = n ? sum_reff / n : 350.0;
        vc->prior_rmax = rmax > 0.0 ? rmax : 600.0;
        vc->archetype = archetype(vc, best_rmax, sn, ar, me);
    }
    /* W663: Mobilitaetsklassen aus den Daten - eine Steigung fuer alle VTs (LoC gemessen 0,48) -> Klassen nach Watttiefe
     * (bis zu BOT_NAV_CLASSES Stufen, jede VT-Art faellt auf die groesste Stufe <= ihrer Watttiefe); sonst Tabelle mit der
     * kleinsten Watttiefe (vorsichtig). */
    {
        int nvt = m->n_vts < BOT_MAX_VT_TYPES ? m->n_vts : BOT_MAX_VT_TYPES, same_climb = nvt > 0, nf = 0, j;
        double fords[BOT_MAX_VT_TYPES], fmin = 1e9;
        for (i = 0; i < nvt; i++) {
            double f = m->ford_in > 0.0 ? m->ford_in : m->vcaps[i].ford;
            if (fabs(m->vcaps[i].climb - m->vcaps[0].climb) > 1e-9) same_climb = 0;
            if (f < fmin) fmin = f;
            for (j = 0; j < nf && fabs(fords[j] - f) > 0.25; j++) {}
            if (j == nf) fords[nf++] = f;
        }
        if (same_climb && nf >= 1) {
            for (i = 1; i < nf; i++) { /* aufsteigend sortieren */
                double t = fords[i];
                for (j = i; j > 0 && fords[j - 1] > t; j--) fords[j] = fords[j - 1];
                fords[j] = t;
            }
            for (k = 0; k < BOT_NAV_CLASSES; k++) { /* hoechstens 4 Stufen: gleichmaessig aus den sortierten Werten */
                int src = nf <= BOT_NAV_CLASSES ? (k < nf ? k : nf - 1) : (k * (nf - 1)) / (BOT_NAV_CLASSES - 1);
                m->cls_climb[k] = m->vcaps[0].climb;
                m->cls_ford[k] = fords[src];
            }
        } else {
            for (k = 0; k < BOT_NAV_CLASSES; k++) if (fmin < 1e8) m->cls_ford[k] = bmin(m->cls_ford[k], fmin);
        }
        for (i = 0; i < nvt; i++) {
            bot_vt_caps *vc = &m->vcaps[i];
            vc->mclass = 0;
            for (k = 0; k < BOT_NAV_CLASSES; k++)
                if (m->cls_climb[k] <= vc->climb + 1e-9 && m->cls_ford[k] <= vc->ford + 1e-9 && m->cls_ford[k] >= m->cls_ford[vc->mclass]) vc->mclass = k;
        }
    }
}
