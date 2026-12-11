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

/* W733: Ticks, bis eine Rakete des Spielmodells X m geflogen ist (FUN_000CB360/FUN_000CBAA0: Weg je Tick v x BOT_TICK_S x f, f ab 1 je Tick
 * x accel_f bis v_max_f). Ohne Modell (v_max_f 0) die alte Schaetzung bot_t_flight. Hoechstens 1200 Ticks (Lebensdauer im Spiel). */
int bot_guided_ticks(const bot_weapon_caps *wc, double X)
{
    double s = 0.0, f = 1.0;
    int n;
    if (wc->v_proj <= 1.0) return 0;
    if (wc->v_max_f < 1.0) return (int)(bot_t_flight(wc, X) / BOT_TICK_S + 0.5);
    for (n = 0; n < 1200 && s < X; n++) {
        s += wc->v_proj * BOT_TICK_S * f;
        f = bmin(f * wc->accel_f, wc->v_max_f);
    }
    return n;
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

/* W730: Bahnhoehe auf Distanz d (relativ zur Muendung), wenn das Spiel flach-ballistisch auf den Punkt (X, Y) zielt (FUN_000CCB30) */
static int ray_path_height(double v, double g, double X, double Y, double d, double *yd)
{
    double phi, c;
    if (!bot_ballistic_pitch(v, g, X, Y, 0, &phi)) return 0;
    c = bot_cos(phi);
    if (c < 0.05) return 0;
    *yd = d * bot_sin(phi) / c - g * d * d / (2.0 * v * v * c * c);
    return 1;
}

/* W730 freies Feuer, wenn das Spiel das Rohr legt (vm.aim_rmax): Zielpunkt P = Augenknoten + Fadenkreuz-Strahl(th) x L (L = Reichweite der
 * Waffe, FUN_000B8B00), Elevation flach-ballistisch Muendung -> P (FUN_000CCB30). Gesucht der Strahl-Nick th (oben positiv), bei dem die Bahn
 * auf der Zieldistanz d die Hoehe h hat; e = Augenknoten ueber der Muendung, h relativ zur Muendung. Die Bahnhoehe bei d waechst mit th ->
 * Halbierung in [-lim, lim] (deterministisch, 40 Schritte). 1 = Bahn trifft h auf 0,5 m. Vorher stellte die KI den Arm wie ein Rohr
 * (Muendung -> Ziel + eigener Abfall) - das Spiel schoss damit um (d / L) x e + Durchhang zu hoch. */
int bot_aim_ray_pitch(double v, double g, double L, double e, double d, double h, double lim, double *th)
{
    double lo = -lim, hi = lim, yd = 0.0, mid = 0.0;
    int k, ok = 0;
    if (L < 1.0 || d < 1.0 || v <= 1.0 || lim <= 0.0) return 0;
    for (k = 0; k < 40; k++) {
        mid = 0.5 * (lo + hi);
        if (!ray_path_height(v, g, L * bot_cos(mid), e + L * bot_sin(mid), d, &yd) || yd > h) hi = mid;
        else lo = mid;
    }
    mid = 0.5 * (lo + hi);
    ok = ray_path_height(v, g, L * bot_cos(mid), e + L * bot_sin(mid), d, &yd) && fabs(yd - h) < 0.5;
    if (ok) *th = mid;
    return ok;
}

/* Trefferchance einer Waffe auf ein Ziel mit Trefferradius hit_r (Konzept §3.1 Feuerdisziplin):
 * Streuung x Distanz, Flugzeit x Quergeschwindigkeit (Rest nach Vorhalt) + Ausweichraum, eigene Zielabweichung,
 * Abwertung ueber 70 % der Maximalreichweite. */
double bot_p_hit(const bot_weapon_caps *wc, double d, double v_cross, double lead, double aim_err, double v_self,
                 double hit_r)
{
    return bot_p_hit_u(wc, d, v_cross, lead, aim_err, v_self, hit_r, 1.0, NULL);
}

/* W800: Stufendosierung der Flaechenwirkung - Godlike/Ass (Gefechtsmodell 2) voll, Veteran ordentlich, Rekrut zielt weiter direkt (alte Annahme) */
double bot_area_use(const bot_profile *p)
{
    if (!p || !(p->feat & BOT_F_AREA)) return 0.0;
    return p->model >= 2 ? 1.0 : (p->model == 1 ? 0.6 : 0.0);
}

static double p_cover(double r, double sig_s, double sig_m)
{
    return r <= 0.0 ? 0.0 : bmin(1.0, r / sig_s) * bmin(1.0, r / bmax(sig_m, 1e-3));
}

/* W800: Wirkung in der Flaeche (FUN_000CF8F0: jeder Gegner-VT waagrecht < Waffe+0x18 unter dem Sprengpunkt; FUN_000D52A0: direkt getroffen
 * voller Schaden, sonst Mindestschaden Waffe+0x36). Das Ziel liegt in der Flaeche, wenn die Bahn waagrecht hoechstens area_reach am Ziel
 * vorbeigeht (Zuender 4: Sprengung ueber dem Zielpunkt, Zuender 7: Zerlegung unter Lock erst <= burst_r / 2 vom Ziel). Faecher: jedes Projektil
 * i liegt um d x tan((i - (n-1)/2) x fan) seitlich (FUN_000CCFB0). Stufe u: Reichweite der Flaeche hit_r + u x (area_reach - hit_r). */
double bot_p_hit_u(const bot_weapon_caps *wc, double d, double v_cross, double lead, double aim_err, double v_self, double hit_r, double u,
                   double *dmg_frac)
{
    double t, sig_s, sig_m, p, frac;
    if (dmg_frac) *dmg_frac = 0.0;
    if (!wc->usable || d > wc->r_max || d < wc->r_min) return 0.0;
    t = bot_t_flight(wc, d);
    if (wc->guided) {
        p = 0.85 - 0.25 * bclamp(v_cross / 25.0, 0.0, 1.0);
        frac = p;
    } else if (wc->melee) {
        p = 0.9;
        frac = p;
    } else {
        sig_s = d * wc->spread + d * aim_err + v_self * 0.01 * d / 50.0 + 0.5;
        /* Ausweichraum: ein stehendes Ziel weicht kaum aus (Anteil waechst mit der Quergeschwindigkeit) */
        sig_m = v_cross * t * (1.0 - bclamp(lead, 0.0, 1.0)) + 0.5 * BOT_JINK_ACC * t * t * bclamp(0.15 + v_cross / 8.0, 0.0, 1.0);
        if (wc->burst_r > 0.0 && u > 0.0) {
            double reach = hit_r + bclamp(u, 0.0, 1.0) * bmax(wc->area_reach - hit_r, 0.0), pa = 0.0, pd;
            int n = wc->fan > 0.0 && wc->n_proj > 1 ? wc->n_proj : 1, i;
            for (i = 0; i < n; i++) {
                double off = n > 1 ? d * tan(fabs((double)i - 0.5 * (double)(n - 1)) * wc->fan) : 0.0;
                pa += p_cover(reach - off, sig_s, sig_m);
            }
            pa /= (double)n;
            pd = wc->airburst ? 0.0 : p_cover(hit_r, sig_s, sig_m); /* Luftzerleger: zerlegt sich vor dem Ziel, kein Direkttreffer */
            p = bmax(pa, pd);
            frac = pd + (p - pd) * wc->area_share;
        } else {
            double r = hit_r;
            if (wc->area) r += wc->area_radius * 0.7;
            p = p_cover(r, sig_s, sig_m);
            frac = p;
        }
    }
    /* W668: Abwertung erst ab 85 % der Reichweite (vorher 70 %; Lauf B0M2: 200-400 m 40 % Treffer, Modell sagte deutlich weniger) */
    if (d > 0.85 * wc->r_max && wc->r_max > 1.0) {
        double k = 1.0 - 0.8 * (d - 0.85 * wc->r_max) / (0.15 * wc->r_max);
        p *= k;
        frac *= k;
    }
    if (dmg_frac) *dmg_frac = bclamp(frac, 0.0, 1.0);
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

static void weapon_caps(const bot_weapon_data *wd, bot_weapon_caps *wc, double max_pitch, int game_aim)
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
    /* W805: Nahkampf-Trefferpruefung (Zuender 5, FUN_000D61F0): Strahllaenge aus dem Waffensatz, ohne Spielmodell 20 m vom Arm (kleinster Wert der
     * Spieldaten) */
    if (wc->melee) {
        wc->melee_len = (wd->valid & BOT_WD_MELEE_LEN) && wd->melee_len > 1.0 ? wd->melee_len : 20.0;
        wc->melee_body = (wd->valid & BOT_WD_MELEE_LEN) ? wd->melee_body : 0;
    }
    /* W730: legt das Spiel das Rohr (vm.aim_rmax), loest es Steilfeuer auf dem hohen Ast (keine Hebelgrenze) und erst ab Waffe+0x20 - naeher
     * zielt es fest auf diese Entfernung (FUN_000CCB30 Fall 0/4: Haubitzen 900 m, Granate weit hinter dem Ziel); flache Loesung bei
     * Flugbahntyp 1/2/3/9/13 */
    wc->aim_flat = (wd->valid & BOT_WD_TRAJ) && (wd->traj == 1 || wd->traj == 2 || wd->traj == 3 || wd->traj == 9 || wd->traj == 13);
    wc->v_aim = (wd->valid & BOT_WD_VAIM) && wd->v_aim > 1.0 ? wd->v_aim : wd->v_proj;
    if (game_aim && wc->indirect) {
        wc->max_pitch = 0.5 * BOT_PI - 0.01;
        if ((wd->valid & BOT_WD_AIMMIN) && wd->aim_min > wc->r_min && wd->aim_min < wc->r_max) wc->r_min = wd->aim_min;
    }
    if (wd->valid & BOT_WD_GUIDE) {
        /* W733 Lenkmodell des Spiels (FUN_000CBAA0): Wenderate je Tick nach Lenkklasse Waffe+0x3D (1: 0,2 Grad, 2: Gier 0,8 / Nick 0,5, 3: 1,5,
         * 5: Gier 12 / Nick 0,5), Suchkegel (Gier) 60 Grad bei Klasse 3, 144 bei 5, sonst 45 */
        static const double k_turn[6][3] = { { 0.0, 0.0, 0.7853982 }, { 0.0034907, 0.0034907, 0.7853982 }, { 0.0139626, 0.0087266, 0.7853982 },
                                             { 0.0261799, 0.0261799, 1.0471976 }, { 0.0, 0.0, 0.7853982 }, { 0.2094395, 0.0087266, 2.5132741 } };
        int g = wd->guide >= 0 && wd->guide < 6 ? wd->guide : 0;
        if (wc->guided) {
            wc->turn_yaw = k_turn[g][0];
            wc->turn_pitch = k_turn[g][1];
            wc->seeker_cone = k_turn[g][2];
        }
        wc->v_max_f = wd->v_max_f > 1.0 ? wd->v_max_f : 1.0;
        wc->accel_f = wd->accel_f > 1.0 ? wd->accel_f : 1.0;
        /* Luftzerleger (Zuender 7, FUN_000D6940): erst nach Waffe+0x20 Flugweg scharf, unter Lock Zerlegung <= Waffe+0x18 / 2 waagrecht vom Ziel,
         * Wirkung auf jeden VT unter dem Sprengpunkt <= Waffe+0x18 waagrecht (FUN_000CF8F0) - also nur Ziele ab aim_min - burst_r / 2. Den
         * Wirkradius in der Trefferchance setzt W800 fuer Zuender 4 und 7 gemeinsam (unten; nur fuer Zuender 7 verschob er die Waffenwahl von den
         * Haubitzen zu den Mehrfachraketen, W733 Labor M) */
        if (game_aim && wd->fuse == 7 && wd->burst_r > 1.0 && (wd->valid & BOT_WD_AIMMIN) && wd->aim_min > 0.0) {
            wc->airburst = 1;
            wc->r_min = bmax(wd->aim_min - 0.5 * wd->burst_r, 0.0);
        }
        /* W800: Flaechenwirkung aus dem Waffensatz (Zuender 4 Haubitzen/AVTGM, 7 Mehrfachraketen): Wirkradius Waffe+0x18, Mindestschaden +0x36
         * (0 = voller Schaden), Faecher +0x3E - ersetzt die Vorgabe 15 m (W730/W733 offen). Wirkt in der Trefferchance je Stufe (bot_p_hit_u) */
        if (game_aim && (wd->fuse == 4 || wd->fuse == 7) && wd->burst_r > 1.0) {
            wc->burst_r = wd->burst_r;
            wc->area_reach = wd->fuse == 7 ? 0.5 * wd->burst_r : wd->burst_r;
            wc->area_share = wd->dmg_min > 0 && wd->damage > 1.0 ? bmin(1.0, (double)wd->dmg_min / wd->damage) : 1.0;
            wc->fan = wd->fan_deg > 0.0 ? wd->fan_deg * (BOT_PI / 180.0) : 0.0;
            wc->n_proj = pps;
        }
    }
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
    for (i = 0; i < m->n_weapons && i < BOT_MAX_WEAPONS; i++) /* W717: Vorzeichen = Hebelrichtung */
        weapon_caps(&m->weapon[i], &m->wcaps[i], fabs(m->vm.aim_y_per_unit) * m->vm.lever_max, m->vm.aim_rmax);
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
