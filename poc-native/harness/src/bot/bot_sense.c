/* bot_sense.c - W661 BOT-AI: Wahrnehmung. Sichtlinie ueber Hoehenraster und Gebaeude (Waffe ~14 m, Ziel ~9 m
 * ueber Boden), Team-Weltbild (bekannt = ein Verbuendeter sieht den Gegner), Bedroher, toter Winkel, Deckung,
 * Feuerlinie (SB1-Regel). Fairness §6: Gegner-LP nur grob, Gegner-Waffen aus Vorannahme + Beobachtung. */
#include "bot_internal.h"

double bot_ground(const bot_map *m, double x, double z)
{
    double fx, fz, tx, tz, h00, h10, h01, h11;
    int i, j;
    if (!(m->valid & BOT_M_HEIGHT) || m->hw < 2 || m->hh < 2 || m->h_cell <= 0.0) return 0.0;
    fx = (x - m->h_x0) / m->h_cell;
    fz = (z - m->h_z0) / m->h_cell;
    fx = bclamp(fx, 0.0, (double)(m->hw - 1) - 1e-9);
    fz = bclamp(fz, 0.0, (double)(m->hh - 1) - 1e-9);
    i = (int)fx;
    j = (int)fz;
    tx = fx - i;
    tz = fz - j;
    h00 = m->height[j * m->hw + i];
    h10 = m->height[j * m->hw + i + 1];
    h01 = m->height[(j + 1) * m->hw + i];
    h11 = m->height[(j + 1) * m->hw + i + 1];
    return (h00 * (1.0 - tx) + h10 * tx) * (1.0 - tz) + (h01 * (1.0 - tx) + h11 * tx) * tz;
}

/* 2D-Strecke gegen Gebaeudequader: Eintrittsparameter in [0,1] oder -1 */
static double seg_box(const bot_map *m, int k, double ax, double az, double bx, double bz, double grow)
{
    const bot_building *b = &m->building[k];
    double c = m->bld_cs[k][0], s = m->bld_cs[k][1];
    /* lokale Achsen: u = (cos, -sin) bezogen auf Gier (Gier dreht +z zu +x) */
    double rax = ax - b->cx, raz = az - b->cz, rbx = bx - b->cx, rbz = bz - b->cz;
    double au = rax * c - raz * s, av = rax * s + raz * c;
    double bu = rbx * c - rbz * s, bv = rbx * s + rbz * c;
    double du = bu - au, dv = bv - av, t0 = 0.0, t1 = 1.0;
    double hx = b->hx + grow, hz = b->hz + grow;
    if (du > -1e-12 && du < 1e-12) { if (au < -hx || au > hx) return -1.0; }
    else {
        double ta = (-hx - au) / du, tb = (hx - au) / du;
        if (ta > tb) { double t = ta; ta = tb; tb = t; }
        if (ta > t0) t0 = ta;
        if (tb < t1) t1 = tb;
        if (t0 > t1) return -1.0;
    }
    if (dv > -1e-12 && dv < 1e-12) { if (av < -hz || av > hz) return -1.0; }
    else {
        double ta = (-hz - av) / dv, tb = (hz - av) / dv;
        if (ta > tb) { double t = ta; ta = tb; tb = t; }
        if (ta > t0) t0 = ta;
        if (tb < t1) t1 = tb;
        if (t0 > t1) return -1.0;
    }
    return t0;
}

/* W663: Hindernisraster - Hoehe (m) des hoechsten Hindernisses in einer Scheibe (Mitte x/z, Radius r), 0 = frei.
 * Befahrbare Flaechen (BOT_OCC_DECK) zaehlen nicht. */
int bot_occ_max(const bot_map *m, double x, double z, double r)
{
    int i0, i1, j0, j1, i, j, best = 0;
    double r2;
    if (!(m->valid & BOT_M_OCC) || m->o_cell <= 0.0) return 0;
    i0 = (int)floor((x - r - m->o_x0) / m->o_cell);
    i1 = (int)floor((x + r - m->o_x0) / m->o_cell);
    j0 = (int)floor((z - r - m->o_z0) / m->o_cell);
    j1 = (int)floor((z + r - m->o_z0) / m->o_cell);
    if (i0 < 0) i0 = 0;
    if (j0 < 0) j0 = 0;
    if (i1 >= m->ow) i1 = m->ow - 1;
    if (j1 >= m->oh) j1 = m->oh - 1;
    r2 = (r + m->o_cell * 0.5) * (r + m->o_cell * 0.5);
    for (j = j0; j <= j1; j++)
        for (i = i0; i <= i1; i++) {
            int v = m->occ[j * m->ow + i];
            double dx, dz;
            if (v <= BOT_OCC_DECK || v <= best) continue;
            dx = m->o_x0 + (i + 0.5) * m->o_cell - x;
            dz = m->o_z0 + (j + 0.5) * m->o_cell - z;
            if (dx * dx + dz * dz <= r2) best = v;
        }
    return best;
}

/* W663: Anzahl befahrbarer Rasterzellen (Bruecke/Platte) im Quadrat um x/z (Halbkante r) */
int bot_occ_deck(const bot_map *m, double x, double z, double r)
{
    int i0, i1, j0, j1, i, j, n = 0;
    if (!(m->valid & BOT_M_OCC) || m->o_cell <= 0.0) return 0;
    i0 = (int)floor((x - r - m->o_x0) / m->o_cell);
    i1 = (int)floor((x + r - m->o_x0) / m->o_cell);
    j0 = (int)floor((z - r - m->o_z0) / m->o_cell);
    j1 = (int)floor((z + r - m->o_z0) / m->o_cell);
    if (i0 < 0) i0 = 0;
    if (j0 < 0) j0 = 0;
    if (i1 >= m->ow) i1 = m->ow - 1;
    if (j1 >= m->oh) j1 = m->oh - 1;
    for (j = j0; j <= j1; j++)
        for (i = i0; i <= i1; i++) n += m->occ[j * m->ow + i] == BOT_OCC_DECK;
    return n;
}

/* W663: Anteil belegter Rasterzellen (Prozent) im Quadrat um x/z mit Halbkante r */
int bot_occ_frac(const bot_map *m, double x, double z, double r)
{
    int i0, i1, j0, j1, i, j, n = 0, t = 0;
    if (!(m->valid & BOT_M_OCC) || m->o_cell <= 0.0) return 0;
    i0 = (int)floor((x - r - m->o_x0) / m->o_cell);
    i1 = (int)floor((x + r - m->o_x0) / m->o_cell);
    j0 = (int)floor((z - r - m->o_z0) / m->o_cell);
    j1 = (int)floor((z + r - m->o_z0) / m->o_cell);
    if (i0 < 0) i0 = 0;
    if (j0 < 0) j0 = 0;
    if (i1 >= m->ow) i1 = m->ow - 1;
    if (j1 >= m->oh) j1 = m->oh - 1;
    for (j = j0; j <= j1; j++)
        for (i = i0; i <= i1; i++) { t++; n += m->occ[j * m->ow + i] > BOT_OCC_DECK; }
    return t ? n * 100 / t : 0;
}

/* Punkt in einem Gebaeude (um r vergroessert)? Rueckgabe Index+1 oder 0 (Hindernisraster: BOT_MAX_BUILDINGS + 1) */
int bot_building_hit(const bot_map *m, double x, double z, double r)
{
    int k;
    if (bot_occ_max(m, x, z, r) > 0) return BOT_MAX_BUILDINGS + 1;
    if (!(m->valid & BOT_M_BUILDINGS)) return 0;
    for (k = 0; k < m->n_buildings; k++) {
        const bot_building *b = &m->building[k];
        double dx = x - b->cx, dz = z - b->cz, u, v;
        if (dx * dx + dz * dz > (m->bld_r[k] + r) * (m->bld_r[k] + r)) continue;
        u = dx * m->bld_cs[k][0] - dz * m->bld_cs[k][1];
        v = dx * m->bld_cs[k][1] + dz * m->bld_cs[k][0];
        if (u >= -(b->hx + r) && u <= b->hx + r && v >= -(b->hz + r) && v <= b->hz + r) return k + 1;
    }
    return 0;
}

/* W698: Sichtlinie auf Ebenenkarten. Abtastung je halbe Zelle (ohne die Zellen der Endpunkte): gesperrt in Fels (kein Boden),
 * unter dem untersten Boden (-1 m) und in einer Wandzelle der Lage, auf deren Boden die Linie verlaeuft. Decken und Plattendicke
 * misst lb_layers nicht (nur nach oben weisende Flaechen) - eine Linie ueber dem Boden gilt dort als frei. */
static int los_layers(const bot_map *m, double ax, double az, double ya, double bx, double bz, double yb)
{
    double dx = bx - ax, dz = bz - az, len = bot_hypot2(dx, dz), t, x, z, y, f0, f1;
    int n, k, i, j, c, l;
    if (m->o_cell <= 0.0) return 1;
    n = (int)(len / (0.5 * m->o_cell));
    for (k = 1; k < n; k++) {
        t = (double)k / (double)n;
        if (t * len < 0.75 * m->o_cell || (1.0 - t) * len < 0.75 * m->o_cell) continue;
        x = ax + dx * t;
        z = az + dz * t;
        y = ya + (yb - ya) * t;
        i = (int)floor((x - m->o_x0) / m->o_cell);
        j = (int)floor((z - m->o_z0) / m->o_cell);
        if (i < 0 || j < 0 || i >= m->ow || j >= m->oh) continue;
        c = j * m->ow + i;
        if (!m->onl[c]) return 0;
        f0 = m->ofh_y0 + m->ofh[0][c];
        if (y < f0 - 1.0) return 0;
        l = 0;
        if (m->onl[c] >= 2) { /* Lage = Boden unter der Linie */
            f1 = m->ofh_y0 + m->ofh[1][c];
            if (y >= f1 - 1.0) l = 1;
        }
        if ((l ? m->occ1[c] : m->occ[c]) > BOT_OCC_DECK) return 0;
    }
    return 1;
}

int bot_los(const bot_map *m, bot_vec3 a, double ha, bot_vec3 b, double hb)
{
    double dx = b.x - a.x, dz = b.z - a.z, len = bot_hypot2(dx, dz), ya = a.y + ha, yb = b.y + hb, step, t;
    int n, k;
    if (len < 1.0) return 1;
    if (m->valid & BOT_M_LAYERS) { /* W698: Ebenen (Tunnelkarten) statt Hoehenraster und Fels-Saeulen */
        if (!los_layers(m, a.x, a.z, ya, b.x, b.z, yb)) return 0;
    } else if (m->valid & BOT_M_HEIGHT) {
        step = bclamp(m->h_cell * 0.5, 8.0, 25.0);
        n = (int)(len / step);
        for (k = 1; k < n; k++) {
            t = (double)k / (double)n;
            if (bot_ground(m, a.x + dx * t, a.z + dz * t) > ya + (yb - ya) * t) return 0;
        }
    }
    if ((m->valid & BOT_M_OCC) && !(m->valid & BOT_M_LAYERS) && m->o_cell > 0.0) { /* W663: Hindernisraster (Gebaeude, Felsen) mit Hoehe */
        n = (int)(len / m->o_cell);
        for (k = 1; k < n; k++) {
            double x, z;
            int i, j, v;
            t = (double)k / (double)n;
            x = a.x + dx * t;
            z = a.z + dz * t;
            i = (int)floor((x - m->o_x0) / m->o_cell);
            j = (int)floor((z - m->o_z0) / m->o_cell);
            if (i < 0 || j < 0 || i >= m->ow || j >= m->oh) continue;
            v = m->occ[j * m->ow + i];
            if (v > BOT_OCC_DECK && bot_ground(m, x, z) + v > ya + (yb - ya) * t) return 0;
        }
    }
    if (m->valid & BOT_M_BUILDINGS) {
        double minx = bmin(a.x, b.x), maxx = bmax(a.x, b.x), minz = bmin(a.z, b.z), maxz = bmax(a.z, b.z);
        for (k = 0; k < m->n_buildings; k++) {
            const bot_building *bd = &m->building[k];
            double r = m->bld_r[k], tt, hl, gb;
            if (bd->cx + r < minx || bd->cx - r > maxx || bd->cz + r < minz || bd->cz - r > maxz) continue;
            tt = seg_box(m, k, a.x, a.z, b.x, b.z, 0.0);
            if (tt < 0.0) continue;
            hl = ya + (yb - ya) * tt;
            gb = bot_ground(m, bd->cx, bd->cz);
            if (gb + bd->height > hl) return 0;
        }
    }
    return 1;
}

int bot_enemy(const bot_ctx *c, int i)
{
    const bot_vt *v = &c->w->vt[i];
    if (i == c->s->platz || !v->present || !v->alive) return 0;
    if (c->s->side < 0 || v->side < 0) return 1;
    return v->side != c->s->side;
}

int bot_ally(const bot_ctx *c, int i)
{
    const bot_vt *v = &c->w->vt[i];
    if (i == c->s->platz || !v->present || !v->alive) return 0;
    if (c->s->side < 0 || v->side < 0) return 0;
    return v->side == c->s->side;
}

double bot_rel_angle(double from_yaw, bot_vec3 from, bot_vec3 to)
{
    return fabs(bot_wrap(bearing(from, to) - from_yaw));
}

/* Anteil des Schadens, den ein Ziel (Faehigkeit tc) auf uns bringt, wenn wir im Winkel alpha zu seiner Nase stehen
 * und mit Winkelgeschwindigkeit omega um es kreisen (Gefechtsmodell §4.2): Der tote Winkel haelt nur, solange
 * omega > Drehrate des Ziels. Liegt er nicht schon an (alpha_me innerhalb des Waffenbereichs) und ist omega zu klein,
 * ist er unerreichbar - das Ziel dreht schneller nach, als wir herumkommen. */
double bot_blind_factor(const bot_vt_caps *tc, double alpha, double omega, double alpha_me)
{
    double t_bring;
    if (alpha <= tc->arm_range) return 1.0;
    if (omega >= tc->turn_rate * 1.05) return 0.08;
    if (alpha_me < tc->arm_range - 0.1) return 1.0;
    t_bring = (alpha - tc->arm_range) / bmax(tc->turn_rate - omega, 1e-3);
    return 1.0 - 0.9 * bmin(t_bring, 12.0) / 12.0;
}

/* SB1-Feuerlinie: Verbuendeter naeher als Ziel, < 10 Grad (< 40 m: 20 Grad), < 7,5 m Hoehenunterschied */
int bot_friend_in_line(const bot_ctx *c, bot_vec3 target)
{
    /* W685: Abstand des Verbuendeten zur Schusslinie statt fester Winkel (10 Grad waren auf 300 m ein 50 m breiter Schlauch -
     * Lauf VV0: Seite 0 hielt 23 % der Lebenszeit Feuer wegen "freund"). Gesperrt, wenn er zwischen mir und dem Ziel naeher
     * als VT-Breite + Sicherheitsrand + Streuung an der Linie steht (Hoehe: Linie Waffe -> Ziel auf seiner Distanz). */
    int i;
    double tx = target.x - c->own->pos.x, tz = target.z - c->own->pos.z, td = bot_hypot2(tx, tz), ux, uz;
    if (td < 1.0) return 0;
    ux = tx / td;
    uz = tz / td;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v = &c->w->vt[i];
        double dx, dz, along, cross, ly;
        if (!bot_ally(c, i)) continue;
        dx = v->pos.x - c->own->pos.x;
        dz = v->pos.z - c->own->pos.z;
        along = dx * ux + dz * uz;
        if (along <= 1.0 || along >= td - 5.0) continue;
        cross = fabs(dx * uz - dz * ux);
        ly = c->own->pos.y + (target.y - c->own->pos.y) * (along / td);
        if (cross < 8.0 + 0.03 * along && fabs(v->pos.y - ly) < 12.0) return 1;
    }
    return 0;
}

/* Deckung in der Naehe (Gebaeude oder Gelaendekante hoeher als ein VT)? */
int bot_near_cover(const bot_map *m, bot_vec3 p, double radius)
{
    int k;
    double g0 = bot_ground(m, p.x, p.z);
    if (bot_building_hit(m, p.x, p.z, radius)) return 1;
    if (!(m->valid & BOT_M_HEIGHT)) return 0;
    for (k = 0; k < 8; k++) {
        double a = k * (BOT_PI / 4.0);
        if (bot_ground(m, p.x + bot_sin(a) * radius, p.z + bot_cos(a) * radius) > g0 + 12.0) return 1;
    }
    return 0;
}

/* Wahrnehmung alle 5 Ticks (gestaffelt): eigene Sicht, Team-Weltbild, letzte Positionen, beobachtete Waffen;
 * LP-Verlauf jede Sekunde. */
void bot_sense_update(bot_ctx *c)
{
    bot_state *s = c->s;
    const bot_map *m = c->m;
    const bot_world *w = c->w;
    double vr = m->vm.view_range;
    int i, j;
    if (!(w->valid & BOT_W_VTS)) { s->known = s->seen = 0; return; }
    if (c->tick >= s->next_sense) {
        uint16_t seen = 0, known = 0;
        s->next_sense = (int)c->tick + 5;
        for (i = 0; i < BOT_MAX_VT; i++) {
            const bot_vt *e = &w->vt[i];
            if (!bot_enemy(c, i)) continue;
            /* W719: Sichtlinie Augenknoten -> Zielknoten je VT-Typ (wie die Lock-Sichtpruefung des Spiels, FUN_00095840) */
            if (dist2d(c->own->pos, e->pos) <= vr && bot_los(m, c->own->pos, c->me->eye_h, e->pos, m->vcaps[e->type].aim_h)) {
                seen |= (uint16_t)(1u << i);
                known |= (uint16_t)(1u << i);
                continue;
            }
            for (j = 0; j < BOT_MAX_VT; j++) {
                const bot_vt *a = &w->vt[j];
                if (!bot_ally(c, j)) continue;
                if (dist2d(a->pos, e->pos) <= vr && bot_los(m, a->pos, m->vcaps[a->type].eye_h, e->pos, m->vcaps[e->type].aim_h)) {
                    known |= (uint16_t)(1u << i);
                    break;
                }
            }
        }
        /* wer uns lockt oder getroffen hat, ist bekannt (Warnung im Cockpit) */
        if (w->valid & BOT_W_OWN_LOCKED_BY) known |= (uint16_t)(w->own.locked_by & 0x3FFu);
        if ((w->valid & BOT_W_OWN_ATTACKER) && w->own.last_attacker >= 0 && w->own.last_attacker < BOT_MAX_VT &&
            bot_enemy(c, w->own.last_attacker))
            known |= (uint16_t)(1u << w->own.last_attacker);
        s->seen = seen;
        s->known = known;
        for (i = 0; i < BOT_MAX_VT; i++) {
            if (known & (1u << i)) {
                s->last_seen[i] = w->vt[i].pos;
                s->last_seen_tick[i] = (int)c->tick;
            }
        }
    }
    for (i = 0; i < BOT_MAX_VT; i++) { /* Waffen nur beobachtet (Muendungsfeuer, Geschoss) */
        const bot_vt *e = &w->vt[i];
        if (!bot_enemy(c, i) || !(s->known & (1u << i))) continue;
        /* W691: Seitenschritt gesehen (Querfahrt > 9 m/s zum Rumpf - ein Seitenschritt schiebt den VT mit bis zu ~50 m/s quer, Fahren
         * und Drehen kaum) - dieser Gegner weicht schweren Granaten aus (Waffenwahl) */
        if (((s->seen >> i) & 1) && fabs(e->vel.x * bot_cos(e->hull_yaw) - e->vel.z * bot_sin(e->hull_yaw)) > 9.0) s->dodge_seen[i] = (int)c->tick;
        if (((s->seen >> i) & 1) && e->chaff > 0) s->chaff_seen |= (uint16_t)(1u << i); /* W810: Chaff gesehen (Lenkwaffe gegen ihn, bot_range.c) */
        if ((w->valid & BOT_W_VT_FIRING) && e->firing && e->fired_weapon != BOT_NONE && e->fired_weapon < m->n_weapons) {
            s->obs_weapon[i] = e->fired_weapon;
            if (dist2d(c->own->pos, e->pos) > s->obs_range[i]) s->obs_range[i] = dist2d(c->own->pos, e->pos);
        }
    }
    if (c->tick >= s->hp_hist_tick + 20) {
        s->hp_hist_tick = (int)c->tick;
        s->hp_hist[3] = s->hp_hist[2];
        s->hp_hist[2] = s->hp_hist[1];
        s->hp_hist[1] = s->hp_hist[0];
        s->hp_hist[0] = (w->valid & BOT_W_OWN_HP) ? w->own.hp : 1.0;
    }
}
